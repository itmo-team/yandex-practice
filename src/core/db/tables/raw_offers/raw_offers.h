#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "contracts/ids.h"
#include "contracts/raw_offer.h"
#include "core/db/tables/table.h"

struct StoredRawOffer {
    public:
        prices::RawOfferId id{};
        prices::RawOffer offer;
};

class RawOffersTable : public Table {
    public:
        using Table::Table;

        prices::RawOfferId Insert(
            std::int64_t run_id,
            const prices::RawOffer& offer);
        std::optional<prices::RawOffer> Get(prices::RawOfferId id) const;
        std::vector<StoredRawOffer> GetByPage(
            prices::PageSnapshotId page_id) const;
};
