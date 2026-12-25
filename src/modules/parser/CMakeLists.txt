add_library(price-parser STATIC parser.cpp)
target_link_libraries(price-parser PUBLIC price-contracts)

add_executable(price-parser-tests parser_test.cpp)
target_link_libraries(price-parser-tests PRIVATE price-parser)
add_test(NAME parser-tests COMMAND price-parser-tests)