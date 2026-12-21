#include "modules/downloader/downloader.h"
#include <curl/curl.h>
#include <cstddef>
#include <string>

static std::size_t WriteHtml(
    char* data,
    std::size_t size,
    std::size_t count,
    void* userdata) {
    std::size_t bytes = size * count;
    std::string* html = static_cast<std::string*>(userdata);
    try {
        html->append(data, bytes);
    } catch (...) {
        return 0;
    }
    return bytes;
}

prices::FetchResult prices::Downloader::Fetch(const Source& source) {
    FetchResult result;
    result.source = source;
    CURL* curl = curl_easy_init();
    if (curl == nullptr) {
        result.error = "Failed to initialize libcurl";
        return result;
    }
    curl_easy_setopt(curl, CURLOPT_URL, source.url.c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, WriteHtml);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &result.html);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "price-analyzer/1.0");
    CURLcode code = curl_easy_perform(curl);
    curl_easy_cleanup(curl);
    if (code != CURLE_OK) {
        result.html.clear();
        result.error = curl_easy_strerror(code);
        return result;
    }
    result.status = FetchStatus::kFetched;
    return result;
}
