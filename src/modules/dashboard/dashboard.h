#pragma once

#include <optional>
#include <string>
#include <vector>

#include "contracts/diff.h"
#include "contracts/ids.h"
#include "contracts/stats.h"

namespace prices {

    class Dashboard {
        public:
        std::string Render(
            SnapshotId snapshot_id,
            const std::vector<GroupStats>& groups,
            const std::optional<SnapshotDiff>& diff = std::nullopt) const;
    };

}  // namespace prices
