#include "core/orchestrator/orchestrator.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <span>
#include <stdexcept>

#include "core/orchestrator/run.h"
#include "modules/dashboard/dashboard.h"

namespace prices {
    namespace {

        void WriteDashboard(
            orchestrator_detail::RunContext& run,
            const SnapshotDiff& diff,
            const std::filesystem::path& path) {
            const auto groups = run.db.group_stats.GetBySnapshot(diff.snapshot_id);
            const auto html = Dashboard{}.Render(diff.snapshot_id, groups, diff);
            run.Save([&] {
                auto temporary = path;
                temporary += ".tmp";
                std::ofstream output(temporary, std::ios::binary);
                output << html;
                output.close();
                if (!output) throw std::runtime_error("Cannot write " + temporary.string());
                std::filesystem::rename(temporary, path);
                run.db.state.SetSnapshotDone(run.id, "dashboard", diff.snapshot_id);
            });
            run.log.Info("dashboard", path.string());
        }

    }  // namespace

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
        auto diff = Publish(run);
        WriteDashboard(run, diff, config_.database_path.parent_path() / "dashboard.html");
        return diff;
    }

    Offer Orchestrator::Normalize(
        const RawOffer& raw_offer,
        RawOfferId raw_offer_id,
        const Source& source) {
        return normalizer_.Normalize(raw_offer, raw_offer_id, source);
    }

}  // namespace prices
