#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "contracts/ids.h"
#include "contracts/keys.h"

namespace prices {

    using Kopecks = std::int64_t;

    enum class ConditionStatus {
        kUnknown,
        kNotApplicable,
        kIncluded,
        kPaidSeparately,
        kApplies,
    };

    struct Condition {
        public:
            ConditionStatus status{ConditionStatus::kUnknown};
            std::optional<Kopecks> amount_kopecks;
    };

    struct Conditions {
        public:
            Condition parts;
            Condition visit;
            Condition diagnostics;
            Condition dismantling;
            Condition min_order;
            Condition surcharge;
    };

    struct Offer {
        public:
            OfferKey key;
            RawOfferId raw_offer_id{};
            std::string company_group;
            GroupKey group;
            std::optional<Kopecks> lower_kopecks;
            std::optional<Kopecks> upper_kopecks;
            Conditions conditions;
    };

}  // namespace prices
