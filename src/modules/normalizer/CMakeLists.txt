add_library(price-normalizer STATIC normalizer.cpp)
target_link_libraries(price-normalizer PUBLIC price-contracts)
