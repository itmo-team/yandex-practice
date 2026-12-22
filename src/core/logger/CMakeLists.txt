add_library(price-logger STATIC logger.cpp)
target_link_libraries(price-logger PUBLIC price-contracts)
