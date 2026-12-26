#include <exception>
#include <iostream>

#include "core/config/config.h"
#include "core/orchestrator/orchestrator.h"

int main() {
    try {
        prices::Orchestrator orchestrator(Config::Load("config.json"));
        const auto diff = orchestrator.Run();
        std::cout << "Snapshot " << diff.snapshot_id << ", added " << diff.added.size()
                  << ", changed " << diff.changed.size() << ", removed " << diff.removed.size() << '\n';
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
