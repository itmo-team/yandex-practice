#pragma once

#include "contracts/ids.h"
#include "contracts/offer.h"
#include "contracts/raw_offer.h"
#include "contracts/source.h"

namespace prices {

    class Normalizer {
        public:
            Offer Normalize(
                const RawOffer& raw_offer,
                RawOfferId raw_offer_id,
                const Source& source
            ) const;
    };

}  // namespace prices
