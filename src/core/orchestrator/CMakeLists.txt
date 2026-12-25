add_library(price-orchestrator STATIC orchestrator.cpp)
target_link_libraries(price-orchestrator
    PUBLIC price-contracts price-normalizer
    PRIVATE price-config
)
