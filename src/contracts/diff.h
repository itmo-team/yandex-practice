#pragma once

#include <optional>
#include <vector>

#include "contracts/ids.h"
#include "contracts/keys.h"

namespace prices {

    enum class PageStatus {
        kProcessed,
        kUnavailable,
        kFailed,
    };

    struct PageResult {
        public:
            SourceId source_id;
            PageStatus status{PageStatus::kFailed};
    };

    struct SnapshotDiff {
        public:
            SnapshotId snapshot_id{};
            std::optional<SnapshotId> previous_id;
            std::vector<PageResult> pages;
            std::vector<OfferKey> added;
            std::vector<OfferKey> changed;
            std::vector<OfferKey> removed;
            std::vector<GroupKey> affected_groups;
    };

}  // namespace prices
