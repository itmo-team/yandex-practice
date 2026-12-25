#include "core/db/tables/state/state.h"

#include "core/db/sql_query.h"

void StateTable::SetPageDone(
    std::int64_t run_id,
    std::string_view stage,
    prices::PageSnapshotId page_id) {
    SqlQuery query(db_, R"(
        INSERT INTO state (run_id, stage, page_snapshot_id)
        VALUES (:run_id, :stage, :page_id)
        ON CONFLICT DO NOTHING
    )");

    query.Bind("run_id", run_id);
    query.Bind("stage", stage);
    query.Bind("page_id", page_id);
    query.Execute();
}

std::vector<prices::PageSnapshotId> StateTable::GetDonePages(
    std::int64_t run_id,
    std::string_view stage) const {
    SqlQuery query(db_, R"(
        SELECT page_snapshot_id FROM state
        WHERE run_id = :run_id AND stage = :stage AND page_snapshot_id IS NOT NULL
        ORDER BY page_snapshot_id
    )");

    query.Bind("run_id", run_id);
    query.Bind("stage", stage);

    std::vector<prices::PageSnapshotId> pages;
    while (query.Next()) {
        pages.push_back(query.Integer("page_snapshot_id"));
    }
    return pages;
}

void StateTable::SetSnapshotDone(
    std::int64_t run_id,
    std::string_view stage,
    prices::SnapshotId snapshot_id) {
    SqlQuery query(db_, R"(
        INSERT INTO state (run_id, stage, dataset_snapshot_id)
        VALUES (:run_id, :stage, :snapshot_id)
        ON CONFLICT DO NOTHING
    )");

    query.Bind("run_id", run_id);
    query.Bind("stage", stage);
    query.Bind("snapshot_id", snapshot_id);
    query.Execute();
}

bool StateTable::IsSnapshotDone(
    std::int64_t run_id,
    std::string_view stage,
    prices::SnapshotId snapshot_id) const {
    SqlQuery query(db_, R"(
        SELECT 1 FROM state
        WHERE run_id = :run_id AND stage = :stage
          AND dataset_snapshot_id = :snapshot_id
    )");

    query.Bind("run_id", run_id);
    query.Bind("stage", stage);
    query.Bind("snapshot_id", snapshot_id);
    return query.Next();
}
