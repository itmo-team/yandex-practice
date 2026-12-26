#include "modules/benchmarks/benchmarks.h"

#include <chrono>
#include <cstddef>
#include <iostream>
#include <thread>
#include <vector>

bool TestTime() {
    prices::Benchmarks benchmarks;
    std::chrono::steady_clock::time_point started_at = std::chrono::steady_clock::now();
    benchmarks.Start();
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    double measured = benchmarks.ElapsedSeconds();
    std::chrono::duration<double> elapsed = std::chrono::steady_clock::now() - started_at;
    if (measured < 0.1 || measured > elapsed.count()) {
        return false;
    }
    started_at = std::chrono::steady_clock::now();
    benchmarks.Start();
    measured = benchmarks.ElapsedSeconds();
    elapsed = std::chrono::steady_clock::now() - started_at;
    return measured >= 0 && measured <= elapsed.count();
}

bool TestMemory() {
    prices::Benchmarks benchmarks;
    prices::BenchmarkResult before = benchmarks.GetResult();
    if (!before.peak_memory_bytes.has_value()) {
        return false;
    }
    std::uint64_t peak = 0;
    {
        std::vector<char> memory(64 * 1024 * 1024);
        volatile char* bytes = memory.data();
        for (std::size_t i = 0; i < memory.size(); i += 4096) {
            bytes[i] = 1;
        }
        prices::BenchmarkResult during = benchmarks.GetResult();
        if (!during.peak_memory_bytes.has_value()) {
            return false;
        }
        peak = during.peak_memory_bytes.value();
    }
    prices::BenchmarkResult after = benchmarks.GetResult();
    return peak >= before.peak_memory_bytes.value() + 32 * 1024 * 1024 &&
           after.peak_memory_bytes.has_value() && after.peak_memory_bytes.value() >= peak;
}

int main() {
    if (!TestTime()) {
        std::cerr << "Time measurement test failed\n";
        return 1;
    }
    if (!TestMemory()) {
        std::cerr << "Peak memory measurement test failed\n";
        return 1;
    }
    std::cout << "All benchmark tests passed\n";
    return 0;
}
