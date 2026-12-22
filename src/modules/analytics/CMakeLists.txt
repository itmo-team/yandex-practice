add_library(price-analytics STATIC analytics.cpp)
target_link_libraries(price-analytics PUBLIC price-contracts)
