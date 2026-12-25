#include "modules/downloader/downloader.h"

#include <iostream>
#include <optional>
#include <string>

bool CheckFetch(const std::string& url, std::optional<int> expected_code, prices::FetchStatus expected_status) {
    prices::Source source{};
    source.url = url;
    prices::Downloader downloader;
    prices::FetchResult result = downloader.Fetch(source);
    if (result.status != expected_status || result.http_status != expected_code) {
        return false;
    }
    if (expected_status == prices::FetchStatus::kFetched) {
        return result.html == "<html>price</html>" && result.error.empty();
    }
    return result.html.empty() && !result.error.empty();
}

int main(int argc, char** argv) {
    if (argc != 3) {
        return 1;
    }
    std::string url = argv[1];
    if (!CheckFetch(url + "/prices", 200, prices::FetchStatus::kFetched)) {
        std::cerr << "HTML download failed\n";
        return 1;
    }
    if (!CheckFetch(url + "/redirect", 200, prices::FetchStatus::kFetched)) {
        std::cerr << "Redirect failed\n";
        return 1;
    }
    if (!CheckFetch(url + "/missing", 404, prices::FetchStatus::kUnavailable)) {
        std::cerr << "Incorrect handling of HTTP 404\n";
        return 1;
    }
    if (!CheckFetch(argv[2], std::nullopt, prices::FetchStatus::kUnavailable)) {
        std::cerr << "Incorrect handling of connection failure\n";
        return 1;
    }
    if (!CheckFetch(url + "/empty", 200, prices::FetchStatus::kUnavailable) ||
        !CheckFetch(url + "/blank", 200, prices::FetchStatus::kUnavailable)) {
        std::cerr << "Incorrect handling of empty HTML\n";
        return 1;
    }
    return 0;
}
