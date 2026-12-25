cmake_minimum_required(VERSION 3.20)

project(price-analyzer LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(CTest)

# Contracts
add_subdirectory(src/contracts)

# Core
add_subdirectory(src/core/config)
add_subdirectory(src/core/db)
add_subdirectory(src/core/logger)
add_subdirectory(src/core/storage)
add_subdirectory(src/core/orchestrator)

# Modules
add_subdirectory(src/modules/analytics)
add_subdirectory(src/modules/benchmarks)
add_subdirectory(src/modules/downloader)
add_subdirectory(src/modules/normalizer)
add_subdirectory(src/modules/parser)
add_subdirectory(src/modules/comparison)
add_subdirectory(src/modules/dashboard)

# Executable
add_executable(price-analyzer src/main.cpp)

target_link_libraries(price-analyzer PRIVATE
    price-contracts
    price-config
    price-db
    price-logger
    price-storage
    price-orchestrator
    price-analytics
    price-benchmarks
    price-downloader
    price-normalizer
    price-parser
    price-comparison
    price-dashboard
)