#include "core/logger/logger.h"

#include <ctime>
#include <iomanip>
#include <stdexcept>

Logger::Logger(const std::filesystem::path& path) {
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path());
    }

    file_.open(path, std::ios::app);
    if (!file_) {
        throw std::runtime_error("Cannot open log file " + path.string());
    }
}

void Logger::Info(std::string_view stage, std::string_view message) {
    Write("INFO", stage, message);
}

void Logger::Warning(std::string_view stage, std::string_view message) {
    Write("WARNING", stage, message);
}

void Logger::Error(std::string_view stage, std::string_view message) {
    Write("ERROR", stage, message);
}

void Logger::Write(std::string_view level, std::string_view stage, std::string_view message) {
    auto now = std::time(nullptr);
    file_ << std::put_time(std::gmtime(&now), "%Y-%m-%dT%H:%M:%SZ")
          << " [" << level << "] [" << stage << "] " << message << std::endl;

    if (!file_) {
        throw std::runtime_error("Cannot write to log file");
    }
}
