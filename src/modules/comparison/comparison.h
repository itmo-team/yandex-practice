#pragma once

#include <optional>
#include <vector>

#include "contracts/diff.h"
#include "contracts/ids.h"
#include "contracts/offer.h"

namespace prices {

    class Comparison {
        public:
            SnapshotDiff Compare(
                SnapshotId snapshot_id,
                std::optional<SnapshotId> previous_id,
                const std::vector<Offer>& previous_offers,
                const std::vector<Offer>& current_offers,
                const std::vector<PageResult>& pages) const;
    };

}  // namespace prices
