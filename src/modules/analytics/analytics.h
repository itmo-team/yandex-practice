#pragma once

#include <vector>

#include "contracts/ids.h"
#include "contracts/keys.h"
#include "contracts/offer.h"
#include "contracts/stats.h"

namespace prices {

    class Analytics {
        public:
            std::vector<GroupStats> Calculate(
                SnapshotId snapshot_id,
                const std::vector<Offer>& offers,
                const std::vector<GroupKey>& groups) const;
    };

}  // namespace prices
