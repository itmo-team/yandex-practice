add_library(price-downloader STATIC downloader.cpp)
target_link_libraries(price-downloader PUBLIC price-contracts)
