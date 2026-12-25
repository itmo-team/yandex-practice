#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

#include "contracts/ids.h"
#include "core/db/tables/table.h"

class StateTable : public Table {
    public:
        using Table::Table;

        void SetPageDone(
            std::int64_t run_id,
            std::string_view stage,
            prices::PageSnapshotId page_id);

        std::vector<prices::PageSnapshotId> GetDonePages(
            std::int64_t run_id,
            std::string_view stage) const;

        void SetSnapshotDone(
            std::int64_t run_id,
            std::string_view stage,
            prices::SnapshotId snapshot_id);

        bool IsSnapshotDone(
            std::int64_t run_id,
            std::string_view stage,
            prices::SnapshotId snapshot_id) const;
};
