add_library(price-config STATIC config.cpp)
target_link_libraries(price-config PUBLIC price-contracts)
