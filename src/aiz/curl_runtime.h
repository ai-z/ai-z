#pragma once

#include <curl/curl.h>

namespace aiz {

// Initialize before the UI starts its worker threads. Both custom view imports
// and inference polling use libcurl.
struct CurlRuntime {
  CURLcode status = curl_global_init(CURL_GLOBAL_DEFAULT);
  ~CurlRuntime() {
    if (status == CURLE_OK) curl_global_cleanup();
  }
};
inline const CurlRuntime kCurlRuntime;

}  // namespace aiz
