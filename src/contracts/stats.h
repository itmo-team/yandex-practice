#pragma once

#include <cstddef>
#include <optional>

#include "contracts/ids.h"
#include "contracts/keys.h"

namespace prices {

    struct GroupStats {
        public:
            SnapshotId snapshot_id{};
            GroupKey group;
            std::size_t offer_count{};
            std::size_t company_count{};
            std::optional<double> median_kopecks;
            std::optional<double> p25_kopecks;
            std::optional<double> p75_kopecks;
    };

}  // namespace prices
