#ifdef _WIN32
#include <windows.h>
#endif
#include "modules/benchmarks/benchmarks.h"
#ifdef _WIN32
#include <psapi.h>
#else
#include <sys/resource.h>
#endif

void prices::Benchmarks::Start() {
    started_at_ = std::chrono::steady_clock::now();
}

double prices::Benchmarks::ElapsedSeconds() const {
    std::chrono::duration<double> elapsed = std::chrono::steady_clock::now() - started_at_;
    return elapsed.count();
}

std::optional<std::uint64_t> prices::Benchmarks::PeakMemoryBytes() {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS counters{};
    if (!GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters))) {
        return std::nullopt;
    }
    return counters.PeakWorkingSetSize;
#else
    rusage usage{};
    if (getrusage(RUSAGE_SELF, &usage) != 0) {
        return std::nullopt;
    }
#ifdef __APPLE__
    return static_cast<std::uint64_t>(usage.ru_maxrss);
#else
    return static_cast<std::uint64_t>(usage.ru_maxrss) * 1024;
#endif
#endif
}

prices::BenchmarkResult prices::Benchmarks::GetResult() const {
    BenchmarkResult result;
    result.elapsed_seconds = ElapsedSeconds();
    result.peak_memory_bytes = PeakMemoryBytes();
    return result;
}
