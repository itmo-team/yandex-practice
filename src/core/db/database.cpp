#include "core/db/database.h"

#include <stdexcept>
#include <string>

#include "core/db/schema.h"
#include "core/db/sql_query.h"

sqlite3* Database::Open(const std::filesystem::path& path) {
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path());
    }

    sqlite3* db = nullptr;
    int result = sqlite3_open(path.string().c_str(), &db);

    if (result == SQLITE_OK) {
        result = sqlite3_exec(db, db_detail::kSchema, nullptr, nullptr, nullptr);
    }

    if (result != SQLITE_OK) {
        std::string error = sqlite3_errmsg(db);
        sqlite3_close_v2(db);
        throw std::runtime_error("Cannot open database " + path.string() + ": " + error);
    }

    return db;
}

Database::~Database() {
    sqlite3_close_v2(db_);
}

std::int64_t Database::DataVersion() const {
    SqlQuery query(db_, "PRAGMA data_version");
    query.Next();
    return query.Integer("data_version");
}

void Database::Transaction(const std::function<void()>& action) {
    SqlQuery(db_, "BEGIN IMMEDIATE").Execute();
    try {
        action();
        SqlQuery(db_, "COMMIT").Execute();
    } catch (...) {
        sqlite3_exec(db_, "ROLLBACK", nullptr, nullptr, nullptr);
        throw;
    }
}
