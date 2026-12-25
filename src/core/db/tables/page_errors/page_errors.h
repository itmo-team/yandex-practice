#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/db/tables/table.h"

struct PageError {
    public:
        std::int64_t run_id{};
        std::string url;
        std::string stage;
        int attempt{};
        std::string occurred_at;
        std::string reason;
};

class PageErrorsTable : public Table {
    public:
        using Table::Table;

        void Insert(const PageError& error);
        std::vector<PageError> GetByRun(std::int64_t run_id) const;
};
