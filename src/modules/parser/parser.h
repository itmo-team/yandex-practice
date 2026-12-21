#pragma once

#include <optional>
#include <string_view>
#include <vector>

#include "contracts/ids.h"
#include "contracts/raw_offer.h"
#include "contracts/source.h"

namespace prices {

    class Parser {
        public:
            std::optional<std::vector<RawOffer>> Parse(
                std::string_view html,
                const Source& source,
                PageSnapshotId page_snapshot_id) const;
    };

}  // namespace prices
