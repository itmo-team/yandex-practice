#include "modules/downloader/downloader.h"

#include <curl/curl.h>

#include <chrono>
#include <cstddef>
#include <ctime>
#include <string>
#include <thread>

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
    std::this_thread::sleep_for(std::chrono::seconds(1));
    std::time_t now = std::time(nullptr);
    std::tm utc{};
#ifdef _WIN32
    gmtime_s(&utc, &now);
#else
    gmtime_r(&now, &utc);
#endif
    char timestamp[21]{};
    std::strftime(timestamp, sizeof(timestamp), "%Y-%m-%dT%H:%M:%SZ", &utc);
    result.attempted_at_utc = timestamp;
    CURL* curl = curl_easy_init();
    if (curl == nullptr) {
        result.error = "Failed to initialize libcurl";
        return result;
    }
    curl_easy_setopt(curl, CURLOPT_URL, source.url.c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, WriteHtml);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &result.html);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "price-analyzer/1.0");
    CURLcode code = curl_easy_perform(curl);
    long http_status = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_status);
    curl_easy_cleanup(curl);
    if (http_status != 0) {
        result.http_status = static_cast<int>(http_status);
    }
    if (code != CURLE_OK) {
        result.html.clear();
        result.error = curl_easy_strerror(code);
        return result;
    }
    if (http_status < 200 || http_status >= 300) {
        result.html.clear();
        result.error = "HTTP status " + std::to_string(http_status);
        return result;
    }
    if (result.html.find_first_not_of(" \t\n\r\f\v") == std::string::npos) {
        result.html.clear();
        result.error = "Empty HTML response";
        return result;
    }
    result.status = FetchStatus::kFetched;
    return result;
}
