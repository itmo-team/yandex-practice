add_library(price-analytics STATIC analytics.cpp)
target_link_libraries(price-analytics PUBLIC price-contracts)

add_executable(price-analytics-tests analytics_test.cpp)
target_link_libraries(price-analytics-tests PRIVATE price-analytics)
add_test(NAME analytics-tests COMMAND price-analytics-tests)