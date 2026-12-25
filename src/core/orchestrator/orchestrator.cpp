#include "core/orchestrator/orchestrator.h"

#include <algorithm>
#include <span>
#include <stdexcept>

#include "core/orchestrator/run.h"

namespace prices {

    Orchestrator::Orchestrator(const Config& config)
        : config_(config), normalizer_(config.operations_path, config.model_path) {}

    SnapshotDiff Orchestrator::Run() {
        if (config_.batch_size == 0) {
            throw std::invalid_argument("batch_size must be greater than zero");
        }
        orchestrator_detail::RunContext run(config_);
        const auto sources = StartRun(run, config_);
        std::span<const Source> remaining = sources;
        while (!remaining.empty()) {
            const auto count = std::min(config_.batch_size, remaining.size());
            ProcessBatch(run, remaining.first(count), normalizer_);
            remaining = remaining.subspan(count);
        }
        return Publish(run);
    }

    Offer Orchestrator::Normalize(
        const RawOffer& raw_offer,
        RawOfferId raw_offer_id,
        const Source& source) {
        return normalizer_.Normalize(raw_offer, raw_offer_id, source);
    }

}  // namespace prices
