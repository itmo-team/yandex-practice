#include "core/db/tables/offers/offers.h"

#include "core/db/sql_query.h"
#include "core/db/tables/group_key.h"

namespace {
    void BindCondition(
        SqlQuery& query,
        const std::string& name,
        const prices::Condition& condition) {
        query.Bind(name + "_status", static_cast<int>(condition.status));
        query.Bind(name + "_kopecks", condition.amount_kopecks);
    }

    prices::Condition ReadCondition(
        const SqlQuery& query,
        const std::string& name) {
        prices::Condition condition;
        condition.status = static_cast<prices::ConditionStatus>(
            query.Integer(name + "_status"));
        condition.amount_kopecks = query.OptionalInteger(name + "_kopecks");
        return condition;
    }
}  // namespace

void OffersTable::Insert(
    prices::SnapshotId snapshot_id,
    const prices::Offer& offer) {
    SqlQuery query(db_, R"(
        INSERT INTO offers (
            dataset_snapshot_id, source_id, local_key, raw_offer_id, company_group,
            city, operation, unit, price_type, composition, lower_kopecks, upper_kopecks,
            parts_status, parts_kopecks, visit_status, visit_kopecks,
            diagnostics_status, diagnostics_kopecks, dismantling_status, dismantling_kopecks,
            min_order_status, min_order_kopecks, surcharge_status, surcharge_kopecks
        ) VALUES (
            :snapshot_id, :source_id, :local_key, :raw_offer_id, :company_group,
            :city, :operation, :unit, :price_type, :composition, :lower_kopecks, :upper_kopecks,
            :parts_status, :parts_kopecks, :visit_status, :visit_kopecks,
            :diagnostics_status, :diagnostics_kopecks, :dismantling_status, :dismantling_kopecks,
            :min_order_status, :min_order_kopecks, :surcharge_status, :surcharge_kopecks
        )
    )");

    query.Bind("snapshot_id", snapshot_id);
    query.Bind("source_id", offer.key.source_id);
    query.Bind("local_key", offer.key.local_key);
    query.Bind("raw_offer_id", offer.raw_offer_id);
    query.Bind("company_group", offer.company_group);
    db_detail::BindGroup(query, offer.group);
    query.Bind("lower_kopecks", offer.lower_kopecks);
    query.Bind("upper_kopecks", offer.upper_kopecks);

    const auto& conditions = offer.conditions;
    BindCondition(query, "parts", conditions.parts);
    BindCondition(query, "visit", conditions.visit);
    BindCondition(query, "diagnostics", conditions.diagnostics);
    BindCondition(query, "dismantling", conditions.dismantling);
    BindCondition(query, "min_order", conditions.min_order);
    BindCondition(query, "surcharge", conditions.surcharge);
    query.Execute();
}

std::vector<prices::Offer> OffersTable::GetBySnapshot(
    prices::SnapshotId snapshot_id) const {
    SqlQuery query(db_, R"(
        SELECT * FROM offers
        WHERE dataset_snapshot_id = :snapshot_id
        ORDER BY source_id, local_key
    )");
    query.Bind("snapshot_id", snapshot_id);

    std::vector<prices::Offer> offers;
    while (query.Next()) {
        prices::Offer& offer = offers.emplace_back();
        offer.key.source_id = query.Text("source_id");
        offer.key.local_key = query.Text("local_key");
        offer.raw_offer_id = query.Integer("raw_offer_id");
        offer.company_group = query.Text("company_group");
        offer.group = db_detail::ReadGroup(query);
        offer.lower_kopecks = query.OptionalInteger("lower_kopecks");
        offer.upper_kopecks = query.OptionalInteger("upper_kopecks");

        auto& conditions = offer.conditions;
        conditions.parts = ReadCondition(query, "parts");
        conditions.visit = ReadCondition(query, "visit");
        conditions.diagnostics = ReadCondition(query, "diagnostics");
        conditions.dismantling = ReadCondition(query, "dismantling");
        conditions.min_order = ReadCondition(query, "min_order");
        conditions.surcharge = ReadCondition(query, "surcharge");
    }
    return offers;
}
