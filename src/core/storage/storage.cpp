#include "core/storage/storage.h"

#include <zlib.h>

#include <stdexcept>

Storage::Storage(std::filesystem::path root_dir)
    : root_dir_(root_dir) {}




std::filesystem::path Storage::GetFilePath(std::string_view path) const {
    std::filesystem::path relative_path(path);
    if (relative_path.is_absolute() || !relative_path.has_filename()) {
        throw std::invalid_argument("Expected a path inside storage");
    }

    for (const auto& part : relative_path) {
        if (part == "..") {
            throw std::invalid_argument("Parent directories are not allowed");
        }
    }

    return root_dir_ / relative_path;
}

void Storage::Save(std::string_view data, std::string_view path) const {
    auto file_path = GetFilePath(path);
    if (file_path.has_parent_path()) {
        std::filesystem::create_directories(file_path.parent_path());
    }

    const auto native_path = file_path.string();
    gzFile file = gzopen(native_path.c_str(), "wb");
    if (!file) {
        throw std::runtime_error("Cannot open " + file_path.string());
    }

    while (!data.empty()) {
        auto chunk = data.substr(0, 1024 * 1024);
        int size = static_cast<int>(chunk.size());
        if (gzwrite(file, chunk.data(), size) != size) {
            gzclose(file);
            throw std::runtime_error("Cannot write " + file_path.string());
        }
        data.remove_prefix(chunk.size());
    }

    if (gzclose(file) != Z_OK) {
        throw std::runtime_error("Cannot finish writing " + file_path.string());
    }
}




std::string Storage::Get(std::string_view path) const {
    auto file_path = GetFilePath(path);
    const auto native_path = file_path.string();
    gzFile file = gzopen(native_path.c_str(), "rb");
    if (!file) {
        throw std::runtime_error("Cannot open " + file_path.string());
    }

    if (gzdirect(file)) {
        gzclose(file);
        throw std::runtime_error("Expected a gzip file: " + file_path.string());
    }

    std::string data;
    char buffer[8192];
    int size;
    while ((size = gzread(file, buffer, sizeof(buffer))) > 0) {
        data.append(buffer, size);
    }

    if (gzclose(file) != Z_OK || size < 0) {
        throw std::runtime_error("Cannot read " + file_path.string());
    }
    return data;
}
