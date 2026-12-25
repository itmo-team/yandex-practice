#pragma once

#include "contracts/ids.h"
#include "contracts/offer.h"
#include "contracts/raw_offer.h"
#include "contracts/source.h"
#include "modules/normalizer/normalizer.h"

struct Config;

namespace prices {

    class Orchestrator {
        public:
            explicit Orchestrator(const Config& config);

            Offer Normalize(
                const RawOffer& raw_offer,
                RawOfferId raw_offer_id,
                const Source& source);

        private:
            Normalizer normalizer_;
    };

}  // namespace prices
