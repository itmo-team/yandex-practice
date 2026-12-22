cmake_minimum_required(VERSION 3.16)

project(price-analyzer LANGUAGES CXX)

include(FetchContent)
FetchContent_Declare(nlohmann_json
    URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
    URL_HASH SHA256=42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa
)
FetchContent_MakeAvailable(nlohmann_json)

add_executable(price-analyzer
    src/main.cpp
    src/core/config/config.cpp
    src/core/db/database.cpp
    src/core/logger/logger.cpp
    src/core/orchestrator/orchestrator.cpp
    src/core/storage/storage.cpp
    src/modules/analytics/analytics.cpp
    src/modules/downloader/downloader.cpp
    src/modules/normalizer/normalizer.cpp
    src/modules/parser/parser.cpp
    src/modules/comparison/comparison.cpp
)

set_target_properties(price-analyzer PROPERTIES
    OUTPUT_NAME price-analyzer
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF
)
target_include_directories(price-analyzer PRIVATE src)
target_link_libraries(price-analyzer PRIVATE nlohmann_json::nlohmann_json)
