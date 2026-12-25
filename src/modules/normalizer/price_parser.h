#pragma once

#include <optional>
#include <string_view>

#include "contracts/offer.h"

namespace prices {

    struct ParsedPrice {
            PriceType type{PriceType::kMissing};
            std::optional<Kopecks> lower_kopecks;
            std::optional<Kopecks> upper_kopecks;
    };

    class PriceParser {
        public:
            ParsedPrice Parse(std::string_view text, std::string_view conditions = {}) const;

            // Parses one amount such as "1 500,50 руб." or "1,5 тыс. руб.".
            static std::optional<Kopecks> ParseMoneyAmount(std::string_view text);
    };

}  // namespace prices
