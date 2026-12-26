find_package(CURL REQUIRED)

add_library(price-downloader STATIC downloader.cpp)
target_link_libraries(price-downloader PUBLIC price-contracts PRIVATE CURL::libcurl)

if(BUILD_TESTING)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_executable(price-downloader-tests downloader_test.cpp)
    target_link_libraries(price-downloader-tests PRIVATE price-downloader)
    add_test(NAME downloader-tests
        COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/test_server.py" $<TARGET_FILE:price-downloader-tests>
    )
    set_tests_properties(downloader-tests PROPERTIES TIMEOUT 25 ENVIRONMENT "NO_PROXY=127.0.0.1;no_proxy=127.0.0.1")
endif()
