add_library(price-parser STATIC parser.cpp)
target_link_libraries(price-parser PUBLIC price-contracts)
