#pragma once

#include "contracts/diff.h"
#include "contracts/ids.h"
#include "contracts/offer.h"
#include "contracts/raw_offer.h"
#include "contracts/source.h"
#include "core/config/config.h"
#include "modules/normalizer/normalizer.h"

namespace prices {

    class Orchestrator {
        public:
            explicit Orchestrator(const Config& config);

            SnapshotDiff Run();

            Offer Normalize(
                const RawOffer& raw_offer,
                RawOfferId raw_offer_id,
                const Source& source);

        private:
            Config config_;
            Normalizer normalizer_;
    };

}  // namespace prices
