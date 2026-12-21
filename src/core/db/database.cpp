#include "core/db/database.h"

#include <stdexcept>
#include <string>

#include "core/db/schema.h"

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
