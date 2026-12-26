#pragma once

#include <string>

#include "contracts/ids.h"

namespace prices {

    struct RawOffer {
        public:
            PageSnapshotId page_snapshot_id{};
            std::string local_key;
            std::string operation;
            std::string price;
            std::string unit;
            std::string conditions;
    };

}  // namespace prices
