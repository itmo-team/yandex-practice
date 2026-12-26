#pragma once

#include <vector>

#include "contracts/ids.h"
#include "contracts/offer.h"
#include "core/db/tables/table.h"

class OffersTable : public Table {
    public:
        using Table::Table;

        void Insert(prices::SnapshotId snapshot_id, const prices::Offer& offer);
        std::vector<prices::Offer> GetBySnapshot(
            prices::SnapshotId snapshot_id) const;
};
