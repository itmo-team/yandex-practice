#pragma once

#include <string>
#include <string_view>

#include "contracts/offer.h"

namespace prices {

    class ConditionsParser {
        public:
            Conditions Parse(
                std::string_view conditions,
                std::string_view operation = {},
                std::string_view price = {}) const;

            std::string ParseComposition(
                std::string_view conditions,
                std::string_view operation,
                std::string_view price,
                const Conditions& parsed_conditions) const;
    };

}  // namespace prices
