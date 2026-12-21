cmake_minimum_required(VERSION 3.16)

project(price-analyzer LANGUAGES CXX)

add_executable(price-analyzer
    src/main.cpp
    src/core/config/config.cpp
    src/core/db/database.cpp
    src/core/logger/logger.cpp
    src/core/orchestrator/orchestrator.cpp
    src/core/storage/storage.cpp
    src/modules/analytics/analytics.cpp
    src/modules/benchmarks/benchmarks.cpp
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

if(WIN32)
    target_link_libraries(price-analyzer PRIVATE Psapi)
endif()

include(CTest)

if(BUILD_TESTING)
    find_package(Threads REQUIRED)
    add_executable(benchmark-tests
        tests/benchmarks_test.cpp
        src/modules/benchmarks/benchmarks.cpp
    )
    set_target_properties(benchmark-tests PROPERTIES
        CXX_STANDARD 17
        CXX_STANDARD_REQUIRED ON
        CXX_EXTENSIONS OFF
    )
    target_include_directories(benchmark-tests PRIVATE src)
    target_link_libraries(benchmark-tests PRIVATE Threads::Threads)
    if(WIN32)
        target_link_libraries(benchmark-tests PRIVATE Psapi)
    endif()
    add_test(NAME benchmarks COMMAND benchmark-tests)
endif()
