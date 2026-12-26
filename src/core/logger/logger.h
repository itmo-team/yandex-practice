#pragma once

#include <filesystem>
#include <fstream>
#include <string_view>

class Logger {
    public:
        explicit Logger(const std::filesystem::path& path);

        void Info(std::string_view stage, std::string_view message);
        void Warning(std::string_view stage, std::string_view message);
        void Error(std::string_view stage, std::string_view message);

    private:
        void Write(std::string_view level, std::string_view stage, std::string_view message);

        std::ofstream file_;
};
