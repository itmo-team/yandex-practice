#pragma once

#include "contracts/keys.h"
#include "core/db/sql_query.h"

namespace db_detail {
    inline void BindGroup(SqlQuery& query, const prices::GroupKey& group) {
        query.Bind("city", group.city);
        query.Bind("operation", group.operation);
        query.Bind("unit", group.unit);
        query.Bind("price_type", static_cast<int>(group.price_type));
        query.Bind("composition", group.composition);
    }

    inline prices::GroupKey ReadGroup(const SqlQuery& query) {
        prices::GroupKey group;
        group.city = query.Text("city");
        group.operation = query.Text("operation");
        group.unit = query.Text("unit");
        group.price_type =
            static_cast<prices::PriceType>(query.Integer("price_type"));
        group.composition = query.Text("composition");
        return group;
    }
}  // namespace db_detail
