#include "core/db/tables/raw_offers/raw_offers.h"

#include "core/db/sql_query.h"

namespace {
    prices::RawOffer ReadOffer(const SqlQuery& query) {
        prices::RawOffer offer;
        offer.page_snapshot_id = query.Integer("page_snapshot_id");
        offer.local_key = query.Text("local_key");
        offer.operation = query.Text("operation");
        offer.price = query.Text("price");
        offer.unit = query.Text("unit");
        offer.conditions = query.Text("conditions");
        return offer;
    }
}  // namespace

prices::RawOfferId RawOffersTable::Insert(
    std::int64_t run_id,
    const prices::RawOffer& offer) {
    SqlQuery query(db_, R"(
        INSERT INTO raw_offers (
            run_id, page_snapshot_id, local_key, operation, price, unit, conditions
        ) VALUES (
            :run_id, :page_snapshot_id, :local_key, :operation, :price, :unit, :conditions
        )
    )");

    query.Bind("run_id", run_id);
    query.Bind("page_snapshot_id", offer.page_snapshot_id);
    query.Bind("local_key", offer.local_key);
    query.Bind("operation", offer.operation);
    query.Bind("price", offer.price);
    query.Bind("unit", offer.unit);
    query.Bind("conditions", offer.conditions);
    return query.InsertAndGetId();
}

std::optional<prices::RawOffer> RawOffersTable::Get(
    prices::RawOfferId id) const {
    SqlQuery query(db_, "SELECT * FROM raw_offers WHERE id = :id");
    query.Bind("id", id);

    if (!query.Next()) {
        return std::nullopt;
    }
    return ReadOffer(query);
}

std::vector<StoredRawOffer> RawOffersTable::GetByPage(
    prices::PageSnapshotId page_id) const {
    SqlQuery query(db_, R"(
        SELECT * FROM raw_offers
        WHERE page_snapshot_id = :page_id ORDER BY id
    )");

    query.Bind("page_id", page_id);

    std::vector<StoredRawOffer> rows;
    while (query.Next()) {
        rows.push_back({query.Integer("id"), ReadOffer(query)});
    }
    return rows;
}
