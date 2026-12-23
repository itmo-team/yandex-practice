find_package(SQLite3 3.24 REQUIRED)

add_library(price-db STATIC
    database.cpp
    sql_query.cpp
    tables/dataset_snapshots/dataset_snapshots.cpp
    tables/group_stats/group_stats.cpp
    tables/offers/offers.cpp
    tables/page_errors/page_errors.cpp
    tables/page_snapshots/page_snapshots.cpp
    tables/raw_offers/raw_offers.cpp
    tables/state/state.cpp
)
target_link_libraries(price-db PUBLIC price-contracts ${SQLite3_LIBRARIES})
target_include_directories(price-db PUBLIC ${SQLite3_INCLUDE_DIRS})

include(CTest)
if(BUILD_TESTING)
    add_executable(database-tests "${PROJECT_SOURCE_DIR}/tests/database.cpp")
    target_link_libraries(database-tests PRIVATE price-db)
    add_test(NAME database COMMAND database-tests)
endif()
