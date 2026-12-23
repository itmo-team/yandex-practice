#pragma once

#include <filesystem>
#include <string>
#include <string_view>

class Storage {
    public:
        explicit Storage(std::filesystem::path root_dir);

        void Save(std::string_view data, std::string_view path) const;
        std::string Get(std::string_view path) const;

    private:
        std::filesystem::path GetFilePath(std::string_view path) const;

        std::filesystem::path root_dir_;
};
