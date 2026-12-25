#include "core/db/tables/dataset_snapshots/dataset_snapshots.h"

#include "core/db/sql_query.h"

prices::SnapshotId DatasetSnapshotsTable::Insert(
    const DatasetSnapshot& snapshot) {
    SqlQuery query(db_, R"(
        INSERT INTO dataset_snapshots (created_at, rules_version)
        VALUES (:created_at, :rules_version)
    )");

    query.Bind("created_at", snapshot.created_at);
    query.Bind("rules_version", snapshot.rules_version);
    return query.InsertAndGetId();
}

std::optional<DatasetSnapshot> DatasetSnapshotsTable::Get(
    prices::SnapshotId id) const {
    SqlQuery query(db_, "SELECT * FROM dataset_snapshots WHERE id = :id");
    query.Bind("id", id);

    if (!query.Next()) {
        return std::nullopt;
    }

    DatasetSnapshot snapshot;
    snapshot.id = id;
    snapshot.created_at = query.Text("created_at");
    snapshot.rules_version = query.Text("rules_version");
    return snapshot;
}

std::optional<DatasetSnapshot> DatasetSnapshotsTable::GetLatest() const {
    SqlQuery query(db_, "SELECT id FROM dataset_snapshots ORDER BY id DESC LIMIT 1");
    if (!query.Next()) return std::nullopt;
    return Get(query.Integer("id"));
}

std::optional<prices::SnapshotId> DatasetSnapshotsTable::GetPublishedId()
    const {
    SqlQuery query(
        db_, "SELECT snapshot_id FROM published_snapshot WHERE slot = 1");

    if (!query.Next()) {
        return std::nullopt;
    }
    return query.Integer("snapshot_id");
}

void DatasetSnapshotsTable::Publish(prices::SnapshotId id) {
    SqlQuery query(db_, R"(
        INSERT INTO published_snapshot (slot, snapshot_id) VALUES (1, :id)
        ON CONFLICT(slot) DO UPDATE SET snapshot_id = excluded.snapshot_id
    )");

    query.Bind("id", id);
    query.Execute();
}
