#include "core/config/config.h"

#include <fstream>
#include <nlohmann/json.hpp>
#include <stdexcept>

Config Config::Load(const std::filesystem::path& path) {
    std::ifstream file(path);
    if (!file) {
        throw std::runtime_error("Cannot open file");
    }

    const auto data = nlohmann::json::parse(file);

    Config config;
    config.sources_path = data.at("sources_path").get<std::string>();
    config.operations_path = data.at("operations_path").get<std::string>();
    config.model_path = data.at("model_path").get<std::string>();
    config.database_path = data.at("database_path").get<std::string>();
    config.storage_path = data.at("storage_path").get<std::string>();
    config.log_path = data.at("log_path").get<std::string>();
    config.batch_size = data.at("batch_size").get<std::size_t>();
    config.rules_version = data.at("rules_version").get<std::string>();

    if (config.sources_path.empty() || config.operations_path.empty() ||
        config.model_path.empty() || config.database_path.empty() ||
        config.storage_path.empty() || config.log_path.empty()) {
        throw std::invalid_argument("Config paths must not be empty");
    }

    return config;
}
