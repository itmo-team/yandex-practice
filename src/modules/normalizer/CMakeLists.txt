include(FetchContent)

set(LLAMA_BUILD_COMMON OFF CACHE BOOL "" FORCE)
set(LLAMA_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(LLAMA_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(LLAMA_BUILD_SERVER OFF CACHE BOOL "" FORCE)
set(LLAMA_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(LLAMA_BUILD_APP OFF CACHE BOOL "" FORCE)
set(LLAMA_BUILD_IS_DEV OFF CACHE BOOL "" FORCE)
set(LLAMA_OPENSSL OFF CACHE BOOL "" FORCE)

FetchContent_Declare(
    llama_cpp
    GIT_REPOSITORY https://github.com/ggml-org/llama.cpp.git
    GIT_TAG v1.1.1
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(llama_cpp)
set_target_properties(llama PROPERTIES CXX_STANDARD 20)

add_library(price-normalizer STATIC
    normalizer.cpp
    classifier.cpp
    price_parser.cpp
    conditions_parser.cpp
    embedding_model.cpp
)
target_link_libraries(price-normalizer
    PUBLIC price-contracts
    PRIVATE llama
)

if(BUILD_TESTING)
    add_executable(normalizer-check normalizer_check.cpp)
    target_link_libraries(normalizer-check PRIVATE price-normalizer)
    foreach(test_group IN ITEMS prices units conditions composition classification normalize invalid)
        add_test(
            NAME normalizer-${test_group}
            COMMAND normalizer-check ${test_group}
        )
    endforeach()

    add_executable(normalizer-embedding-check embedding_similarity_check.cpp)
    target_link_libraries(normalizer-embedding-check PRIVATE price-normalizer)
    add_test(
        NAME normalizer-embedding-similarity
        COMMAND normalizer-embedding-check "${PROJECT_SOURCE_DIR}/models/embedding.gguf"
    )
    set_tests_properties(normalizer-embedding-similarity PROPERTIES SKIP_RETURN_CODE 77)
endif()
