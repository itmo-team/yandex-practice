add_library(price-comparison STATIC comparison.cpp)
target_link_libraries(price-comparison PUBLIC price-contracts)
