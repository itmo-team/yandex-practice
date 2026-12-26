#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "contracts/offer.h"
#include "modules/normalizer/classifier.h"

namespace prices {

    class ConditionsParser {
        public:
            ConditionsParser() = default;
            explicit ConditionsParser(const Classifier& model);

            Conditions Parse(
                std::string_view conditions,
                std::string_view operation = {},
                std::string_view price = {}) const;

            std::string ParseComposition(
                std::string_view conditions,
                std::string_view operation,
                std::string_view price,
                const Conditions& parsed_conditions) const;

        private:
            std::optional<Classifier> subjects_;
    };

}  // namespace prices
