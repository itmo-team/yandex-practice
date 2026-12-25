#include "core/orchestrator/orchestrator.h"

#include "core/config/config.h"

namespace prices {

    Orchestrator::Orchestrator(const Config& config)
        : normalizer_(config.operations_path, config.model_path) {}

    Offer Orchestrator::Normalize(
        const RawOffer& raw_offer,
        RawOfferId raw_offer_id,
        const Source& source) {
        return normalizer_.Normalize(raw_offer, raw_offer_id, source);
    }

}  // namespace prices
