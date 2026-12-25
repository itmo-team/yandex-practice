#include "core/db/tables/group_stats/group_stats.h"

#include "core/db/sql_query.h"
#include "core/db/tables/group_key.h"

void GroupStatsTable::Upsert(const prices::GroupStats& stats) {
    SqlQuery query(db_, R"(
        INSERT INTO group_stats (
            dataset_snapshot_id, city, operation, unit, price_type, composition,
            offer_count, company_count, median_kopecks, p25_kopecks, p75_kopecks
        ) VALUES (
            :snapshot_id, :city, :operation, :unit, :price_type, :composition,
            :offer_count, :company_count, :median_kopecks, :p25_kopecks, :p75_kopecks
        )
        ON CONFLICT(dataset_snapshot_id, city, operation, unit, price_type, composition)
        DO UPDATE SET
            offer_count = excluded.offer_count,
            company_count = excluded.company_count,
            median_kopecks = excluded.median_kopecks,
            p25_kopecks = excluded.p25_kopecks,
            p75_kopecks = excluded.p75_kopecks
    )");

    query.Bind("snapshot_id", stats.snapshot_id);
    db_detail::BindGroup(query, stats.group);
    query.Bind("offer_count", stats.offer_count);
    query.Bind("company_count", stats.company_count);
    query.Bind("median_kopecks", stats.median_kopecks);
    query.Bind("p25_kopecks", stats.p25_kopecks);
    query.Bind("p75_kopecks", stats.p75_kopecks);
    query.Execute();
}

std::vector<prices::GroupStats> GroupStatsTable::GetBySnapshot(
    prices::SnapshotId snapshot_id) const {
    SqlQuery query(db_, R"(
        SELECT * FROM group_stats
        WHERE dataset_snapshot_id = :snapshot_id
        ORDER BY city, operation, unit, price_type, composition
    )");

    query.Bind("snapshot_id", snapshot_id);

    std::vector<prices::GroupStats> result;
    while (query.Next()) {
        prices::GroupStats& stats = result.emplace_back();
        stats.snapshot_id = snapshot_id;
        stats.group = db_detail::ReadGroup(query);
        stats.offer_count = query.Integer("offer_count");
        stats.company_count = query.Integer("company_count");
        stats.median_kopecks = query.OptionalReal("median_kopecks");
        stats.p25_kopecks = query.OptionalReal("p25_kopecks");
        stats.p75_kopecks = query.OptionalReal("p75_kopecks");
    }
    return result;
}
