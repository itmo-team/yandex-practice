#ifdef NDEBUG
#undef NDEBUG
#endif

#include "core/db/database.h"

#include <cassert>
#include <stdexcept>

namespace {
    void ExpectError(auto action) {
        try {
            action();
        } catch (const std::runtime_error&) {
            return;
        }
        assert(false && "Expected a database error");
    }

    void TestOffers() {
        Database db(":memory:");
        assert(!db.page_snapshots.Get(1));
        assert(!db.row_offers.Get(1));

        PageSnapshot page{
            0, "source", "https://example.org", "2026-01-01", "pages/1.gz"};
        auto page_id = db.page_snapshots.Insert(page);
        auto saved = db.page_snapshots.Get(page_id).value();
        assert(saved.id == page_id && saved.source_id == page.source_id);
        assert(saved.html_path == page.html_path && saved.url == page.url);
        assert(saved.downloaded_at == page.downloaded_at);

        prices::RawOffer raw{page_id,  "repair", "Ремонт",
                             "от 0 ₽", "шт",     "O'Brien"};
        auto raw_id = db.row_offers.Insert(11, raw);
        auto rows = db.row_offers.GetByPage(page_id);
        assert(rows.size() == 1 && rows[0].id == raw_id);
        assert(rows[0].offer.conditions == raw.conditions);
        assert(db.row_offers.Get(raw_id).value().price == raw.price);
        assert(db.row_offers.GetByPage(page_id + 1).empty());
        raw.page_snapshot_id = page_id + 1;
        ExpectError([&] { db.row_offers.Insert(11, raw); });

        auto first = db.dataset_snapshots.Insert({0, "2026-01-01", "v1"});
        auto second = db.dataset_snapshots.Insert({0, "2026-01-02", "v1"});
        prices::Offer offer;
        offer.key = {page.source_id, raw.local_key};
        offer.raw_offer_id = raw_id;
        offer.company_group = "company";
        offer.group = {
            "Москва", raw.operation, raw.unit, prices::PriceType::kFrom,
            "base"};
        offer.lower_kopecks = 0;
        offer.conditions.parts = {prices::ConditionStatus::kIncluded, 0};
        offer.conditions.visit = {
            prices::ConditionStatus::kPaidSeparately, 200};
        offer.conditions.diagnostics = {prices::ConditionStatus::kApplies, 300};
        offer.conditions.dismantling = {
            prices::ConditionStatus::kNotApplicable, std::nullopt};
        offer.conditions.min_order = {prices::ConditionStatus::kApplies, 500};
        offer.conditions.surcharge = {
            prices::ConditionStatus::kPaidSeparately, 600};
        db.offers.Insert(first, offer);
        ExpectError([&] { db.offers.Insert(first, offer); });
        assert(db.offers.GetBySnapshot(second).empty());
        offer.upper_kopecks = 5000000000;
        db.offers.Insert(second, offer);
        assert(
            db.offers.GetBySnapshot(second).at(0).upper_kopecks == 5000000000);

        auto offers = db.offers.GetBySnapshot(first);
        assert(offers.size() == 1);
        const auto& row = offers.front();
        assert(
            row.key.source_id == page.source_id &&
            row.key.local_key == raw.local_key);
        assert(
            row.raw_offer_id == raw_id &&
            row.company_group == offer.company_group);
        assert(
            row.group.price_type == prices::PriceType::kFrom &&
            row.group.city == "Москва");
        assert(row.lower_kopecks == 0 && !row.upper_kopecks);
        assert(row.conditions.parts.amount_kopecks == 0);
        assert(row.conditions.visit.amount_kopecks == 200);
        assert(row.conditions.diagnostics.amount_kopecks == 300);
        assert(
            row.conditions.dismantling.status ==
            prices::ConditionStatus::kNotApplicable);
        assert(!row.conditions.dismantling.amount_kopecks);
        assert(row.conditions.min_order.amount_kopecks == 500);
        assert(row.conditions.surcharge.amount_kopecks == 600);
    }

    void TestStatsAndPublication() {
        Database db(":memory:");
        assert(!db.dataset_snapshots.GetPublishedId());
        assert(!db.dataset_snapshots.Get(1));
        auto first = db.dataset_snapshots.Insert({0, "2026-01-01", "v1"});
        auto second = db.dataset_snapshots.Insert({0, "2026-01-02", "v2"});
        assert(db.dataset_snapshots.Get(second).value().rules_version == "v2");
        db.dataset_snapshots.Publish(first);
        db.dataset_snapshots.Publish(second);
        ExpectError([&] { db.dataset_snapshots.Publish(999); });
        assert(db.dataset_snapshots.GetPublishedId() == second);
        db.dataset_snapshots.Publish(first);
        assert(db.dataset_snapshots.GetPublishedId() == first);

        prices::GroupStats stats;
        stats.snapshot_id = first;
        stats.group = {
            "Москва", "Ремонт", "шт", prices::PriceType::kExact, "base"};
        stats.offer_count = 2;
        stats.company_count = 1;
        stats.median_kopecks = 10.5;
        db.group_stats.Upsert(stats);
        assert(
            db.group_stats.GetBySnapshot(first).at(0).median_kopecks == 10.5);
        stats.offer_count = 3;
        stats.median_kopecks.reset();
        stats.p25_kopecks = 0;
        stats.p75_kopecks = 30.25;
        db.group_stats.Upsert(stats);
        auto result = db.group_stats.GetBySnapshot(first);
        assert(result.size() == 1 && result.front().offer_count == 3);
        assert(
            result.front().company_count == 1 &&
            !result.front().median_kopecks);
        assert(
            result.front().p25_kopecks == 0 &&
            result.front().p75_kopecks == 30.25);
        stats.group.composition = "extended";
        db.group_stats.Upsert(stats);
        assert(db.group_stats.GetBySnapshot(first).size() == 2);
        assert(db.group_stats.GetBySnapshot(second).empty());
    }

    void TestProgressAndErrors() {
        Database db(":memory:");
        auto page = db.page_snapshots.Insert({});
        auto snapshot = db.dataset_snapshots.Insert({});
        db.state.SetPageDone(7, "parse", page);
        db.state.SetPageDone(7, "parse", page);
        assert(!db.state.IsSnapshotDone(7, "parse", snapshot));
        db.state.SetSnapshotDone(7, "parse", snapshot);
        db.state.SetSnapshotDone(7, "parse", snapshot);
        assert(db.state.IsSnapshotDone(7, "parse", snapshot));
        assert(!db.state.IsSnapshotDone(8, "parse", snapshot));
        assert(
            db.state.GetDonePages(7, "parse") ==
            std::vector<prices::PageSnapshotId>{page});
        assert(db.state.GetDonePages(7, "download").empty());
        assert(db.state.GetDonePages(8, "parse").empty());
        ExpectError([&] { db.state.SetPageDone(7, "parse", 999); });

        db.page_errors.Insert({7, "url", "parse", 1, "2026-01-01", "Нет цены"});
        db.page_errors.Insert(
            {7, "url", "parse", 2, "2026-01-02", "Нет страницы"});
        auto errors = db.page_errors.GetByRun(7);
        assert(errors.size() == 2 && errors[0].reason == "Нет цены");
        assert(errors[1].attempt == 2 && errors[1].stage == "parse");
        assert(db.page_errors.GetByRun(8).empty());
    }
}  // namespace

int main() {
    TestOffers();
    TestStatsAndPublication();
    TestProgressAndErrors();
}
