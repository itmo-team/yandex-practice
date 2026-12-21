#pragma once
#include <chrono>

namespace prices {
    class Benchmarks {
        public:
        void Start();
        double ElapsedSeconds() const;
        private:
        std::chrono::steady_clock::time_point started_at_ = std::chrono::steady_clock::now();
    };
}
