#include "modules/benchmarks/benchmarks.h"

void prices::Benchmarks::Start() {
    started_at_ = std::chrono::steady_clock::now();
}

double prices::Benchmarks::ElapsedSeconds() const {
    std::chrono::duration<double> elapsed = std::chrono::steady_clock::now() - started_at_;
    return elapsed.count();
}
