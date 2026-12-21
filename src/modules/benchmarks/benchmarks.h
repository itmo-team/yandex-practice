#pragma once
#include <chrono>
#include <cstdint>
#include <optional>

namespace prices {
    class Benchmarks {
        public:
        void Start();
        double ElapsedSeconds() const;
        static std::optional<std::uint64_t> PeakMemoryBytes();
        private:
        std::chrono::steady_clock::time_point started_at_ = std::chrono::steady_clock::now();
    };
}
