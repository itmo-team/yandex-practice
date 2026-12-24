#pragma once

#include <cstddef>
#include <filesystem>
#include <string>

struct Config {
    public:
        std::filesystem::path sources_path;
        std::filesystem::path operations_path;
        std::filesystem::path model_path;
        std::filesystem::path database_path;
        std::filesystem::path storage_path;
        std::filesystem::path log_path;

        std::size_t batch_size;
        std::string rules_version;

        static Config Load(const std::filesystem::path& path);

    private:
        Config() = default;
};
