#include <aiz/tui/custom_view.h>

#include <curl/curl.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <memory>

namespace aiz {
namespace {

namespace fs = std::filesystem;

struct CurlRuntime {
  CURLcode status = curl_global_init(CURL_GLOBAL_DEFAULT);
  ~CurlRuntime() {
    if (status == CURLE_OK) curl_global_cleanup();
  }
};
const CurlRuntime kCurlRuntime;

struct Download {
  std::string text;
  const std::atomic<bool>& cancel;
  bool tooLarge = false;
};

std::size_t receive(char* data, std::size_t size, std::size_t count, void* context) {
  auto& download = *static_cast<Download*>(context);
  const auto remaining = kMaxCustomViewBytes - download.text.size();
  if (size != 0 && count > remaining / size) {
    download.tooLarge = true;
    return 0;
  }
  const auto bytes = size * count;
  download.text.append(data, bytes);
  return bytes;
}

int canceled(void* context, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
  return static_cast<const Download*>(context)->cancel.load() ? 1 : 0;
}

bool downloadView(const std::string& url, const std::atomic<bool>& cancel,
                  std::string& text, std::string& error) {
  if (kCurlRuntime.status != CURLE_OK) {
    error = "Could not initialize HTTPS.";
    return false;
  }
  std::unique_ptr<CURLU, decltype(&curl_url_cleanup)> parts(curl_url(), &curl_url_cleanup);
  if (!parts || curl_url_set(parts.get(), CURLUPART_URL, url.c_str(), CURLU_DISALLOW_USER) != CURLUE_OK) {
    error = "Enter a valid HTTPS URL without embedded credentials.";
    return false;
  }
  std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> request(curl_easy_init(), &curl_easy_cleanup);
  if (!request) {
    error = "Could not initialize HTTPS.";
    return false;
  }
  auto* handle = request.get();
#if LIBCURL_VERSION_NUM >= 0x075500
  const auto allowed = curl_easy_setopt(handle, CURLOPT_PROTOCOLS_STR, "https");
  const auto redirects = curl_easy_setopt(handle, CURLOPT_REDIR_PROTOCOLS_STR, "https");
#else
  const auto allowed = curl_easy_setopt(handle, CURLOPT_PROTOCOLS, static_cast<long>(CURLPROTO_HTTPS));
  const auto redirects = curl_easy_setopt(handle, CURLOPT_REDIR_PROTOCOLS, static_cast<long>(CURLPROTO_HTTPS));
#endif
  if (allowed != CURLE_OK || redirects != CURLE_OK ||
      curl_easy_setopt(handle, CURLOPT_DISALLOW_USERNAME_IN_URL, 1L) != CURLE_OK) {
    error = "Could not restrict the request to HTTPS.";
    return false;
  }
  Download download{{}, cancel};
  download.text.reserve(kMaxCustomViewBytes);
  curl_easy_setopt(handle, CURLOPT_URL, url.c_str());
  curl_easy_setopt(handle, CURLOPT_FOLLOWLOCATION, 1L);
  curl_easy_setopt(handle, CURLOPT_MAXREDIRS, 3L);
  curl_easy_setopt(handle, CURLOPT_CONNECTTIMEOUT_MS, 4000L);
  curl_easy_setopt(handle, CURLOPT_TIMEOUT_MS, 12000L);
  curl_easy_setopt(handle, CURLOPT_NOSIGNAL, 1L);
  curl_easy_setopt(handle, CURLOPT_MAXFILESIZE_LARGE, static_cast<curl_off_t>(kMaxCustomViewBytes));
  curl_easy_setopt(handle, CURLOPT_SSL_VERIFYPEER, 1L);
  curl_easy_setopt(handle, CURLOPT_SSL_VERIFYHOST, 2L);
  curl_easy_setopt(handle, CURLOPT_WRITEFUNCTION, &receive);
  curl_easy_setopt(handle, CURLOPT_WRITEDATA, &download);
  curl_easy_setopt(handle, CURLOPT_NOPROGRESS, 0L);
  curl_easy_setopt(handle, CURLOPT_XFERINFOFUNCTION, &canceled);
  curl_easy_setopt(handle, CURLOPT_XFERINFODATA, &download);
  if (const char* ca = std::getenv("CURL_CA_BUNDLE"); ca && *ca) {
    curl_easy_setopt(handle, CURLOPT_CAINFO, ca);
  }

  const auto result = curl_easy_perform(handle);
  if (download.tooLarge || result == CURLE_FILESIZE_EXCEEDED) {
    error = "View exceeds 128 KiB.";
    return false;
  }
  if (result != CURLE_OK) {
    error = std::string("Download failed: ") + curl_easy_strerror(result);
    return false;
  }
  long status = 0;
  curl_easy_getinfo(handle, CURLINFO_RESPONSE_CODE, &status);
  if (status < 200 || status >= 300) {
    error = "Download failed: HTTP " + std::to_string(status);
    return false;
  }
  text = std::move(download.text);
  return true;
}

std::string importedStem(std::string_view title) {
  std::string slug;
  bool separator = false;
  for (const unsigned char ch : title) {
    if ((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || (ch >= 'A' && ch <= 'Z')) {
      if (separator && !slug.empty()) slug += '-';
      slug += static_cast<char>(ch >= 'A' && ch <= 'Z' ? ch - 'A' + 'a' : ch);
      if (slug.size() >= 40) break;
      separator = false;
    } else {
      separator = true;
    }
  }
  return slug.empty() ? "imported-view" : "imported-" + slug;
}

ViewImportResult storeView(const fs::path& directory, ViewDefinition view, std::string_view text) {
  std::error_code ec;
  fs::create_directories(directory, ec);
  if (ec) return {{}, "Could not create the views directory."};
  std::size_t count = 0;
  const fs::directory_iterator end;
  for (fs::directory_iterator it(directory, ec); !ec && it != end; it.increment(ec)) {
    if (it->path().extension() == ".json" && it->path().filename() != "view.schema.json" &&
        ++count >= kMaxUserCustomViews) return {{}, "The views directory is full."};
  }
  if (ec) return {{}, "Could not read the views directory."};

  const auto stem = importedStem(view.title);
  for (std::size_t i = 1; i <= kMaxUserCustomViews + 1; ++i) {
    auto name = stem + (i == 1 ? "" : "-" + std::to_string(i)) + ".json";
    const auto path = directory / name;
#if defined(_WIN32)
    auto* out = _wfopen(path.c_str(), L"wbx");
#else
    auto* out = std::fopen(path.c_str(), "wbx");
#endif
    if (!out) {
      if (errno == EEXIST) continue;
      return {{}, "Could not create the imported view file."};
    }
    const auto written = std::fwrite(text.data(), 1, text.size(), out);
    const int closeResult = std::fclose(out);
    if (written != text.size() || closeResult != 0) {
      fs::remove(path, ec);
      return {{}, "Could not write the imported view file."};
    }
    auto title = view.title;
    return {ViewEntry{"user:" + name, std::move(title), std::move(view), {}, false}, {}};
  }
  return {{}, "Could not choose a name for the imported view."};
}

}  // namespace

ViewImportResult importCustomView(std::string_view source, const fs::path& userDirectory,
                                  const std::atomic<bool>& cancel) {
  constexpr std::string_view whitespace = " \t\r\n";
  const auto first = source.find_first_not_of(whitespace);
  if (first == std::string_view::npos) return {{}, "Enter an HTTPS URL or a local JSON path."};
  source = source.substr(first, source.find_last_not_of(whitespace) - first + 1);
  if (source.size() >= 2 && source.front() == '"' && source.back() == '"') {
    source.remove_prefix(1);
    source.remove_suffix(1);
  }
  if (source.empty() || source.size() > kMaxCustomViewImportSource ||
      source.find_first_of("\r\n\t") != std::string_view::npos || source.find('\0') != std::string_view::npos) {
    return {{}, "Enter a single HTTPS URL or local JSON path."};
  }
  const auto scheme = source.find("://");
  const bool fromUrl = scheme != std::string_view::npos && scheme != 0 &&
      std::all_of(source.begin(), source.begin() + scheme, [](char ch) {
        return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') ||
               ch == '+' || ch == '-' || ch == '.';
      });
  std::string text;
  std::string error;
  std::optional<ViewDefinition> view;
  if (fromUrl) {
    auto protocol = std::string(source.substr(0, scheme));
    for (char& ch : protocol) {
      if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    }
    if (protocol != "https") return {{}, "Only HTTPS URLs are supported."};
    if (!downloadView(std::string(source), cancel, text, error)) return {{}, std::move(error)};
    view = parseCustomView(text, error);
  } else {
    try {
      auto path = fs::path(std::u8string(source.begin(), source.end()));
#if !defined(_WIN32)
      if (source.starts_with("~/")) {
        if (const char* home = std::getenv("HOME"); home && *home) path = fs::path(home) / path.lexically_relative("~");
      }
#endif
      view = loadCustomView(path, error, &text);
    } catch (const fs::filesystem_error&) {
      return {{}, "Invalid local file path."};
    }
  }
  if (!view) return {{}, std::move(error)};
  if (cancel.load()) return {{}, "Import canceled."};
  return storeView(userDirectory, std::move(*view), text);
}

}  // namespace aiz
