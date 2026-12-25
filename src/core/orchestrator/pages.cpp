#include "core/orchestrator/run.h"

#include <exception>

#include "modules/downloader/downloader.h"
#include "modules/normalizer/normalizer.h"
#include "modules/parser/parser.h"

namespace prices::orchestrator_detail {

    namespace {

        struct Page {
            const Source& source;
            std::optional<PageSnapshot> snapshot;
            PageStatus status{PageStatus::kUnavailable};
        };

        std::optional<PageSnapshot> Download(RunContext& run, const Source& source, std::size_t index) {
            auto saved = run.downloaded.find(source.id);
            if (saved != run.downloaded.end()) return saved->second;

            std::optional<PageSnapshot> page;
            if (run.replay) {
                page = run.db.page_snapshots.GetForSource(*run.previous_id, source.id);
            }
            std::string html;
            if (!page || page->url != source.url) {
                auto result = Downloader{}.Fetch(source);
                if (result.status != FetchStatus::kFetched) {
                    run.Error(source, "download", result.error);
                    return std::nullopt;
                }
                const auto path = std::to_string(run.id) + "/" + std::to_string(index) + ".html.gz";
                html = std::move(result.html);
                page = PageSnapshot{0, source.id, source.url, result.attempted_at_utc, path};
            }

            run.Save([&] {
                if (!html.empty()) run.storage.Save(html, page->html_path);
                page->id = run.db.page_snapshots.Insert(*page);
                run.db.state.SetPageDone(run.id, "download", page->id);
            });
            return page;
        }

        bool Parse(RunContext& run, const Page& page) {
            const auto id = page.snapshot->id;
            if (run.parsed.contains(id)) return true;

            std::optional<std::vector<RawOffer>> rows;
            try {
                const auto html = run.storage.Get(page.snapshot->html_path);
                rows = Parser{}.Parse(html, page.source, id);
            } catch (const std::exception& error) {
                run.Error(page.source, "parse", error.what());
                return false;
            }
            if (!rows) {
                run.Error(page.source, "parse", "Cannot extract price list");
                return false;
            }
            run.Save([&] {
                for (const auto& row : *rows) run.db.row_offers.Insert(run.id, row);
                run.db.state.SetPageDone(run.id, "parse", id);
            });
            return true;
        }

        bool NormalizePage(RunContext& run, const Page& page, Normalizer& normalizer) {
            const auto id = page.snapshot->id;
            if (run.normalized.contains(id)) return true;

            std::vector<Offer> offers;
            const auto rows = run.db.row_offers.GetByPage(id);
            try {
                for (const auto& row : rows) {
                    offers.push_back(normalizer.Normalize(row.offer, row.id, page.source));
                }
            } catch (const std::exception& error) {
                run.Error(page.source, "normalize", error.what());
                return false;
            }
            run.Save([&] {
                for (const auto& offer : offers) run.db.offers.Insert(run.id, offer);
                run.db.state.SetPageDone(run.id, "normalize", id);
            });
            return true;
        }

    }  // namespace

    void ProcessBatch(RunContext& run, std::span<const Source> sources, Normalizer& normalizer) {
        std::vector<Page> pages;
        std::size_t index = run.pages.size();
        for (const auto& source : sources) {
            pages.push_back({source, Download(run, source, index++)});
        }
        for (auto& page : pages) {
            if (!page.snapshot) continue;
            page.status = Parse(run, page) ? PageStatus::kProcessed : PageStatus::kFailed;
        }
        for (auto& page : pages) {
            if (page.status == PageStatus::kProcessed && !NormalizePage(run, page, normalizer)) {
                page.status = PageStatus::kFailed;
            }
            run.pages.push_back({page.source.id, page.status});
        }
    }

}  // namespace prices::orchestrator_detail
