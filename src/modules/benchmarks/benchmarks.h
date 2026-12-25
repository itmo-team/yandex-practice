#pragma once
#include <chrono>
#include <cstdint>
#include <optional>

namespace prices {
    struct BenchmarkResult {
            double elapsed_seconds{};
            std::optional<std::uint64_t> peak_memory_bytes;
    };

    class Benchmarks {
        public:
            void Start();
            double ElapsedSeconds() const;
            static std::optional<std::uint64_t> PeakMemoryBytes();
            BenchmarkResult GetResult() const;

        private:
            std::chrono::steady_clock::time_point started_at_ = std::chrono::steady_clock::now();
    };
}  // namespace prices
