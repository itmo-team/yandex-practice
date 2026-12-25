#pragma once

#include <optional>
#include <string>

#include "contracts/ids.h"
#include "core/db/tables/table.h"

struct DatasetSnapshot {
    public:
        prices::SnapshotId id{};
        std::string created_at;
        std::string rules_version;
};

class DatasetSnapshotsTable : public Table {
    public:
        using Table::Table;

        prices::SnapshotId Insert(const DatasetSnapshot& snapshot);
        std::optional<DatasetSnapshot> Get(prices::SnapshotId id) const;
        std::optional<DatasetSnapshot> GetLatest() const;
        std::optional<prices::SnapshotId> GetPublishedId() const;
        void Publish(prices::SnapshotId id);
};
