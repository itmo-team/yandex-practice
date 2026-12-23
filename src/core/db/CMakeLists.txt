add_library(price-db STATIC database.cpp)
target_link_libraries(price-db PUBLIC price-contracts)
