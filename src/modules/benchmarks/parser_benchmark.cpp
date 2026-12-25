#include <algorithm>
#include <charconv>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

#include "modules/benchmarks/benchmarks.h"
#include "modules/parser/parser.h"

std::string ReadHtml(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    file.exceptions(std::ios::failbit | std::ios::badbit);
    std::string html(std::filesystem::file_size(path), '\0');
    file.read(html.data(), html.size());
    return html;
}

int main(int argc, char** argv) {
    bool verify = argc == 4 && std::string(argv[3]) == "--verify";
    if (argc != 3 && !verify) {
        std::cerr << "Usage: parser-benchmark <directory> <all|batch_size> [--verify]\n";
        return 1;
    }
    std::vector<std::filesystem::path> files;
    try {
        for (const auto& entry : std::filesystem::directory_iterator(argv[1])) {
            if (entry.is_regular_file() && entry.path().extension() == ".html") {
                files.push_back(entry.path());
            }
        }
    } catch (const std::filesystem::filesystem_error& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    if (files.empty()) {
        std::cerr << "No .html files found\n";
        return 1;
    }
    std::sort(files.begin(), files.end());
    std::string mode = argv[2];
    std::size_t batch_size = files.size();
    if (mode != "all") {
        const char* end = mode.data() + mode.size();
        auto parsed = std::from_chars(mode.data(), end, batch_size);
        if (parsed.ec != std::errc{} || parsed.ptr != end || batch_size == 0) {
            std::cerr << "Expected all or a positive batch size\n";
            return 1;
        }
    }
    prices::Parser parser;
    prices::Benchmarks benchmarks;
    std::size_t offers = 0;
    std::size_t failed = 0;
    benchmarks.Start();
    for (std::size_t first = 0; first < files.size();) {
        std::size_t count = std::min(batch_size, files.size() - first);
        std::vector<std::string> pages;
        pages.reserve(count);
        for (std::size_t i = first; i < first + count; ++i) {
            try {
                pages.push_back(ReadHtml(files[i]));
            } catch (const std::exception& error) {
                std::cerr << files[i] << ": " << error.what() << '\n';
                return 1;
            }
        }
        for (std::size_t i = 0; i < count; ++i) {
            prices::Source source{};
            source.id = files[first + i].filename().string();
            source.url = "file://" + files[first + i].generic_string();
            auto rows = parser.Parse(pages[i], source, first + i + 1);
            if (verify) {
                std::cout << std::quoted(source.id) << ' ' << rows.has_value() << ' ' << (rows ? rows->size() : 0) << '\n';
                if (rows) {
                    for (const auto& row : *rows) {
                        std::cout << row.page_snapshot_id << ' ' << std::quoted(row.local_key) << ' ' << std::quoted(row.operation) << ' ' << std::quoted(row.price) << ' ' << std::quoted(row.unit) << ' ' << std::quoted(row.conditions) << '\n';
                    }
                }
            }
            if (rows.has_value()) {
                offers += rows->size();
            } else {
                ++failed;
            }
        }
        first += count;
    }
    if (verify) {
        return offers == 0 || !std::cout ? 1 : 0;
    }
    prices::BenchmarkResult result = benchmarks.GetResult();
    std::cout << "mode,pages,offers,failed_pages,seconds,peak_bytes\n";
    std::cout << mode << ',' << files.size() << ',' << offers << ',' << failed << ',' << result.elapsed_seconds << ',';
    if (result.peak_memory_bytes.has_value()) {
        std::cout << result.peak_memory_bytes.value();
    }
    std::cout << '\n';
    return offers == 0 ? 1 : 0;
}
