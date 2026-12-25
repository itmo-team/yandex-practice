add_library(price-comparison STATIC comparison.cpp)
target_link_libraries(price-comparison PUBLIC price-contracts)

add_executable(price-comparison-tests comparison_test.cpp)
target_link_libraries(price-comparison-tests PRIVATE price-comparison)
add_test(NAME comparison-tests COMMAND price-comparison-tests)