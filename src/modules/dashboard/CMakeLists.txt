add_library(price-dashboard STATIC dashboard.cpp)
target_link_libraries(price-dashboard PUBLIC price-contracts)