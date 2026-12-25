#pragma once

#include <sqlite3.h>

class Table {
    public:
        explicit Table(sqlite3* db)
            : db_(db) {}
        Table(const Table&) = delete;
        Table& operator=(const Table&) = delete;

    protected:
        sqlite3* db_;
};
