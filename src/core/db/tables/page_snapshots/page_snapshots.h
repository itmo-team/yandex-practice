#pragma once

#include <optional>
#include <string>

#include "contracts/ids.h"
#include "core/db/tables/table.h"

struct PageSnapshot {
    public:
        prices::PageSnapshotId id{};
        prices::SourceId source_id;
        std::string url;
        std::string downloaded_at;
        std::string html_path;
};

class PageSnapshotsTable : public Table {
    public:
        using Table::Table;

        prices::PageSnapshotId Insert(const PageSnapshot& page);
        std::optional<PageSnapshot> Get(prices::PageSnapshotId id) const;
        std::optional<PageSnapshot> GetForSource(
            prices::SnapshotId snapshot_id, const prices::SourceId& source_id) const;
};
