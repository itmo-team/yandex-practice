cmake_minimum_required(VERSION 3.16)

project(prices-dashboard LANGUAGES CXX)

add_library(prices-dashboard STATIC dashboard.cpp)

target_include_directories(prices-dashboard
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/../..
)

target_compile_features(prices-dashboard PUBLIC cxx_std_17)
set_target_properties(prices-dashboard PROPERTIES CXX_EXTENSIONS OFF)

if(MSVC)
    target_compile_options(prices-dashboard PRIVATE /utf-8)
endif()
