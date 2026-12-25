#include "core/orchestrator/run.h"

#include <ctime>
#include <fstream>
#include <iterator>
#include <set>
#include <sstream>
#include <stdexcept>

#include "core/config/config.h"
#include "modules/analytics/analytics.h"
#include "modules/comparison/comparison.h"

namespace prices::orchestrator_detail {

    namespace {

        std::string Now() {
            const auto time = std::time(nullptr);
            char timestamp[21]{};
            std::strftime(timestamp, sizeof(timestamp), "%Y-%m-%dT%H:%M:%SZ", std::gmtime(&time));
            return timestamp;
        }

        bool ReadField(std::istream& row, std::string& field) {
            if (row.peek() != '"') return static_cast<bool>(std::getline(row, field, ','));
            // Внутри поля CSV двойная кавычка записывается дважды.
            std::string part;
            do {
                row.get();
                if (!std::getline(row, part, '"') || row.eof()) return false;
                field += part;
                if (row.peek() != '"') break;
                field += '"';
            } while (true);
            return row.get() == ',' || row.eof();
        }

        std::vector<Source> ReadSources(const std::string& csv) {
            std::istringstream input(csv);
            std::string line;
            std::getline(input, line);
            if (line.ends_with('\r')) line.pop_back();
            if (line != "source_id,url,city,company_group,discovery_method") {
                throw std::invalid_argument("Invalid sources.csv header");
            }

            std::vector<Source> sources;
            std::unordered_set<SourceId> ids;
            while (std::getline(input, line)) {
                if (line.ends_with('\r')) line.pop_back();
                if (line.empty()) continue;

                Source source;
                std::istringstream row(line);
                if (!ReadField(row, source.id) || !ReadField(row, source.url) ||
                    !ReadField(row, source.city) || !ReadField(row, source.company_group) ||
                    !ReadField(row, source.discovery_method) || !row.eof() ||
                    source.id.empty() || source.url.empty() || !ids.insert(source.id).second) {
                    throw std::invalid_argument("Invalid or duplicate source: " + line);
                }
                sources.push_back(std::move(source));
            }
            return sources;
        }

        void CalculateStats(RunContext& run, const std::vector<Offer>& offers, const std::vector<GroupKey>& groups) {
            auto& stats = run.db.group_stats;
            const auto updated = Analytics{}.Calculate(run.id, offers, groups);
            std::set<GroupKey> changed;
            for (const auto& row : updated) {
                changed.insert(row.group);
                if (row.offer_count > 0) stats.Upsert(row);
            }
            if (run.previous_id) {
                for (auto& row : stats.GetBySnapshot(*run.previous_id)) {
                    if (changed.contains(row.group)) continue;
                    row.snapshot_id = run.id;
                    stats.Upsert(row);
                }
            }
            run.db.state.SetSnapshotDone(run.id, "analytics", run.id);
        }

    }  // namespace

    RunContext::RunContext(const Config& config)
        : db(config.database_path), storage(config.storage_path), log(config.log_path) {}

    void RunContext::Save(const std::function<void()>& action) {
        db.Transaction([&] {
            // SQLite меняет data_version только при записи из другого соединения.
            if (db.DataVersion() != version) {
                throw std::runtime_error("Another process changed the database during the run");
            }
            action();
        });
    }

    void RunContext::Error(const Source& source, const std::string& stage, const std::string& reason) {
        const int attempt = ++attempts[{source.url, stage}];
        Save([&] { db.page_errors.Insert({id, source.url, stage, attempt, Now(), reason}); });
        log.Warning(stage, source.url + " " + reason);
    }

    std::vector<Source> StartRun(RunContext& run, const Config& config) {
        std::ifstream input(config.sources_path);
        if (!input) throw std::runtime_error("Cannot open " + config.sources_path.string());
        const std::string csv(std::istreambuf_iterator<char>{input}, {});
        auto sources = ReadSources(csv);
        auto& db = run.db;
        run.Save([&] {
            run.previous_id = db.dataset_snapshots.GetPublishedId();
            if (run.previous_id) {
                const auto previous = db.dataset_snapshots.Get(*run.previous_id);
                run.replay = previous->rules_version != config.rules_version;
            }

            // Один запуск создаёт один снимок. Его ID используется и как run_id.
            const auto latest = db.dataset_snapshots.GetLatest();
            if (latest && latest->id != run.previous_id && latest->rules_version == config.rules_version &&
                db.state.IsSnapshotDone(latest->id, "start", latest->id) &&
                !db.state.IsSnapshotDone(latest->id, "publish", latest->id) &&
                run.storage.Get(std::to_string(latest->id) + "/sources.csv.gz") == csv) {
                run.id = latest->id;
                return;
            }
            run.id = db.dataset_snapshots.Insert({0, Now(), config.rules_version});
            run.storage.Save(csv, std::to_string(run.id) + "/sources.csv.gz");
            db.state.SetSnapshotDone(run.id, "start", run.id);
        });

        for (auto id : db.state.GetDonePages(run.id, "download")) {
            auto page = db.page_snapshots.Get(id).value();
            run.downloaded.emplace(page.source_id, std::move(page));
        }
        for (auto id : db.state.GetDonePages(run.id, "parse")) run.parsed.insert(id);
        for (auto id : db.state.GetDonePages(run.id, "normalize")) run.normalized.insert(id);
        for (const auto& error : db.page_errors.GetByRun(run.id)) {
            run.attempts[{error.url, error.stage}] = error.attempt;
        }
        run.log.Info("start", std::to_string(run.id));
        return sources;
    }

    SnapshotDiff Publish(RunContext& run) {
        auto& db = run.db;
        std::vector<Offer> previous;
        if (run.previous_id) previous = db.offers.GetBySnapshot(*run.previous_id);

        std::unordered_set<SourceId> processed;
        for (const auto& page : run.pages) {
            if (page.status == PageStatus::kProcessed) processed.insert(page.source_id);
        }
        SnapshotDiff diff;
        run.Save([&] {
            for (const auto& offer : previous) {
                if (!processed.contains(offer.key.source_id)) db.offers.Insert(run.id, offer);
            }
            const auto offers = db.offers.GetBySnapshot(run.id);
            diff = Comparison{}.Compare(run.id, run.previous_id, previous, offers, run.pages);
            db.state.SetSnapshotDone(run.id, "compare", run.id);
            CalculateStats(run, offers, diff.affected_groups);
            db.dataset_snapshots.Publish(run.id);
            db.state.SetSnapshotDone(run.id, "publish", run.id);
        });
        run.log.Info("publish", std::to_string(run.id));
        return diff;
    }

}  // namespace prices::orchestrator_detail
