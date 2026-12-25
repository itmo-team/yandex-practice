#pragma once

#include <vector>

#include "contracts/ids.h"
#include "contracts/stats.h"
#include "core/db/tables/table.h"

class GroupStatsTable : public Table {
    public:
        using Table::Table;

        void Upsert(const prices::GroupStats& stats);
        std::vector<prices::GroupStats> GetBySnapshot(
            prices::SnapshotId snapshot_id) const;
};
