#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "contracts/diff.h"
#include "contracts/source.h"
#include "core/db/database.h"
#include "core/logger/logger.h"
#include "core/storage/storage.h"

struct Config;

namespace prices {
    class Normalizer;
}  // namespace prices

namespace prices::orchestrator_detail {

    struct RunContext {
        Database db;
        const std::int64_t version{db.DataVersion()};
        Storage storage;
        Logger log;
        SnapshotId id{};
        std::optional<SnapshotId> previous_id;
        bool replay{};
        std::unordered_map<SourceId, PageSnapshot> downloaded;
        std::unordered_set<PageSnapshotId> parsed;
        std::unordered_set<PageSnapshotId> normalized;
        std::vector<PageResult> pages;
        std::map<std::pair<std::string, std::string>, int> attempts;

        explicit RunContext(const Config& config);
        void Save(const std::function<void()>& action);
        void Error(const Source& source, const std::string& stage, const std::string& reason);
    };

    std::vector<Source> StartRun(RunContext& run, const Config& config);
    void ProcessBatch(RunContext& run, std::span<const Source> sources, Normalizer& normalizer);
    SnapshotDiff Publish(RunContext& run);

}  // namespace prices::orchestrator_detail
