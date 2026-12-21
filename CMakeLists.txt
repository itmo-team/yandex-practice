cmake_minimum_required(VERSION 3.20)

project(price-analyzer LANGUAGES CXX)

find_package(SQLite3 3.24 REQUIRED)

add_library(price-db STATIC
    src/core/db/database.cpp
    src/core/db/sql_query.cpp
    src/core/db/tables/dataset_snapshots/dataset_snapshots.cpp
    src/core/db/tables/group_stats/group_stats.cpp
    src/core/db/tables/offers/offers.cpp
    src/core/db/tables/page_errors/page_errors.cpp
    src/core/db/tables/page_snapshots/page_snapshots.cpp
    src/core/db/tables/raw_offers/raw_offers.cpp
    src/core/db/tables/state/state.cpp
)
target_compile_features(price-db PUBLIC cxx_std_23)
target_include_directories(price-db PUBLIC src ${SQLite3_INCLUDE_DIRS})
target_link_libraries(price-db PUBLIC ${SQLite3_LIBRARIES})

include(CTest)
if(BUILD_TESTING)
    add_executable(database-tests tests/database.cpp)
    target_link_libraries(database-tests PRIVATE price-db)
    add_test(NAME database COMMAND database-tests)
endif()

add_executable(price-analyzer
    src/main.cpp
    src/core/config/config.cpp
    src/core/logger/logger.cpp
    src/core/orchestrator/orchestrator.cpp
    src/core/storage/storage.cpp
    src/modules/analytics/analytics.cpp
    src/modules/downloader/downloader.cpp
    src/modules/normalizer/normalizer.cpp
    src/modules/parser/parser.cpp
    src/modules/comparison/comparison.cpp
)

target_link_libraries(price-analyzer PRIVATE price-db)

set_target_properties(price-analyzer PROPERTIES
    OUTPUT_NAME price-analyzer
    CXX_STANDARD 23
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF
)
target_include_directories(price-analyzer PRIVATE src)
