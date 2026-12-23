find_package(ZLIB REQUIRED)

add_library(price-storage STATIC storage.cpp)
target_link_libraries(price-storage
    PUBLIC price-contracts
    PRIVATE ZLIB::ZLIB
)
