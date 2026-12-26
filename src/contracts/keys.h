#pragma once

#include <compare>
#include <string>

#include "contracts/ids.h"

namespace prices {

    enum class PriceType {
        kExact,
        kFrom,
        kRange,
        kConditionalZero,
        kNegotiated,
        kMissing,
    };

    struct OfferKey {
        public:
            SourceId source_id;
            std::string local_key;
    };

    struct GroupKey {
        public:
            std::string city;
            std::string operation;
            std::string unit{"unknown"};
            PriceType price_type{PriceType::kMissing};
            std::string composition{"unknown"};

            auto operator<=>(const GroupKey&) const = default;
    };

}  // namespace prices
