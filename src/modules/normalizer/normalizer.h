#pragma once

#include <filesystem>
#include <memory>
#include <string>
#include <string_view>

#include "contracts/ids.h"
#include "contracts/offer.h"
#include "contracts/raw_offer.h"
#include "contracts/source.h"
#include "modules/normalizer/classifier.h"
#include "modules/normalizer/conditions_parser.h"
#include "modules/normalizer/price_parser.h"

namespace prices {

    class Normalizer {
        public:
            Normalizer(
                const std::filesystem::path& operations_path,
                const std::filesystem::path& model_path);
            explicit Normalizer(std::shared_ptr<Classifier> classifier);

            static std::string NormalizeUnit(std::string_view raw_unit);

            Classifier::Ranking RankOperations(std::string_view operation) const;

            Offer Normalize(
                const RawOffer& raw_offer,
                RawOfferId raw_offer_id,
                const Source& source);

        private:
            std::shared_ptr<Classifier> classifier_;
            PriceParser price_parser_;
            ConditionsParser conditions_parser_;
    };

}  // namespace prices
