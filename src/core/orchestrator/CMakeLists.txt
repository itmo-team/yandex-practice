add_library(price-orchestrator STATIC
    orchestrator.cpp
    run.cpp
    pages.cpp
)

target_link_libraries(price-orchestrator
    PUBLIC
        price-contracts
        price-config
        price-normalizer
    PRIVATE
        price-db
        price-storage
        price-logger
        price-downloader
        price-parser
        price-comparison
        price-analytics
        price-dashboard
)
