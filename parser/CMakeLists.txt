cmake_minimum_required(VERSION 3.16)
project(price_parser LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(price_parser
    src/main.cpp
)

if (MSVC)
    target_compile_options(price_parser PRIVATE /W4 /utf-8)
else()
    target_compile_options(price_parser PRIVATE -Wall -Wextra)
endif()