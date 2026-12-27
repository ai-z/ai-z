#include <aiz/tui/tui_core.h>
#include "tui_widgets.h"

#include <algorithm>
#include <cwchar>
#include <cwctype>
#include <limits>

#if defined(_WIN32)
static int wcwidth_compat(wchar_t ch) {
  if (ch == 0) return 0;
  if (iswcntrl(ch)) return -1;
  return 1;
}
#define wcwidth wcwidth_compat
#endif

namespace aiz {

std::wstring wideText(std::string_view text) {
  std::wstring out;
  for (std::size_t i = 0; i < text.size();) {
    const auto first = static_cast<unsigned char>(text[i++]);
    unsigned int ch = first;
    int extra = 0;
    if (first >= 0xC2 && first <= 0xF4) {
      extra = first < 0xE0 ? 1 : (first < 0xF0 ? 2 : 3);
      ch &= (1u << (6 - extra)) - 1;
    } else if (first >= 0x80) {
      ch = 0xFFFD;
    }
    for (int j = 0; j < extra; ++j) {
      if (i == text.size() || (static_cast<unsigned char>(text[i]) & 0xC0) != 0x80) {
        ch = 0xFFFD;
        break;
      }
      ch = (ch << 6) | (static_cast<unsigned char>(text[i++]) & 0x3F);
    }
    if (ch < 32 || (ch >= 127 && ch <= 159)) ch = ' ';
    if (ch > 0x10FFFF || ch == kWideContinuation || (ch >= 0xD800 && ch <= 0xDFFF) ||
        ch > static_cast<unsigned int>(std::numeric_limits<wchar_t>::max())) ch = 0xFFFD;
    out.push_back(static_cast<wchar_t>(ch));
  }
  return out;
}

void Frame::resize(int w, int h) {
  width = std::max(0, w);
  height = std::max(0, h);
  cells.assign(static_cast<std::size_t>(width * height), Cell{});
}

void Frame::clear(Cell fill) {
  std::fill(cells.begin(), cells.end(), fill);
}

Cell& Frame::at(int x, int y) {
  return cells[static_cast<std::size_t>(y * width + x)];
}

const Cell& Frame::at(int x, int y) const {
  return cells[static_cast<std::size_t>(y * width + x)];
}

void drawText(Frame& f, int x, int y, const std::wstring& s, Style style) {
  if (y < 0 || y >= f.height) return;
  int cx = x;
  for (wchar_t ch : s) {
    if (cx < 0) {
      ++cx;
      continue;
    }
    if (cx >= f.width) break;
    auto& c = f.at(cx, y);
    c.ch = ch;
    c.style = static_cast<std::uint16_t>(style);

    int w = 1;
    if (ch != 0 && ch != L' ' && ch != kWideContinuation) {
      const int ww = ::wcwidth(ch);
      if (ww > 0) w = ww;
    }

    // Mark any extra columns covered by this glyph so backends avoid drawing
    // into them (CJK characters are typically width 2).
    for (int i = 1; i < w; ++i) {
      if (cx + i >= f.width) break;
      auto& cc = f.at(cx + i, y);
      cc.ch = kWideContinuation;
      cc.style = static_cast<std::uint16_t>(style);
    }

    cx += w;
  }
}

std::size_t textWidth(std::wstring_view s) {
  std::size_t w = 0;
  for (wchar_t ch : s) {
    if (ch == kWideContinuation) continue;
    int ww = 1;
    if (ch != 0 && ch != L' ') {
      const int wcw = ::wcwidth(ch);
      if (wcw > 0) ww = wcw;
    }
    w += static_cast<std::size_t>(ww);
  }
  return w;
}

std::wstring clipToWidth(std::wstring_view s, std::size_t maxW) {
  std::wstring out;
  out.reserve(s.size());
  std::size_t w = 0;
  for (wchar_t ch : s) {
    if (ch == kWideContinuation) continue;
    int ww = 1;
    if (ch != 0 && ch != L' ') {
      const int wcw = ::wcwidth(ch);
      if (wcw > 0) ww = wcw;
    }
    if (w + static_cast<std::size_t>(ww) > maxW) break;
    out.push_back(ch);
    w += static_cast<std::size_t>(ww);
  }
  return out;
}

bool appendIfFits(std::wstring& line, const std::wstring& part, int width) {
  if (part.empty()) return false;
  const auto next = line.empty() ? part : line + L"   " + part;
  if (static_cast<int>(textWidth(next)) > width) return false;
  line = next;
  return true;
}

std::wstring takeWrappedLine(std::wstring_view& text, int available) {
  auto part = clipToWidth(text, available);
  if (part.empty()) part = text.substr(0, 1);
  if (part.size() < text.size() && text[part.size()] != L' ') {
    const auto space = part.rfind(L' ');
    if (space != part.npos && space > 0) part.resize(space);
  }
  text.remove_prefix(part.size());
  while (text.starts_with(L' ')) text.remove_prefix(1);
  return part;
}

}  // namespace aiz
