#include "core/db/sql_query.h"

#include <stdexcept>

SqlQuery::SqlQuery(sqlite3* db, const char* sql)
    : db_(db) {
    // SQLite разбирает SQL сейчас, а выполняет его при первом sqlite3_step.
    int result = sqlite3_prepare_v2(db_, sql, -1, &statement_, nullptr);
    CheckResult(result);
}

SqlQuery::~SqlQuery() {
    // Соединением владеет Database. Здесь освобождаем только запрос.
    sqlite3_finalize(statement_);
}

void SqlQuery::CheckResult(int result, int expected) const {
    if (result != expected) {
        throw std::runtime_error(sqlite3_errmsg(db_));
    }
}

// SQLite принимает значения по номеру параметра. Например, :id может иметь
// номер 1.
int SqlQuery::ParameterIndex(const std::string& name) const {
    std::string parameter = ":" + name;
    int index = sqlite3_bind_parameter_index(statement_, parameter.c_str());
    if (index == 0) {
        throw std::invalid_argument("Unknown SQL parameter: " + parameter);
    }
    return index;
}

void SqlQuery::Bind(const std::string& name, std::int64_t value) {
    int index = ParameterIndex(name);
    CheckResult(sqlite3_bind_int64(statement_, index, value));
}

void SqlQuery::Bind(const std::string& name, std::string_view value) {
    int index = ParameterIndex(name);
    // nullptr означал бы SQL NULL. Пустую строку сохраняем как "".
    const char* text = value.empty() ? "" : value.data();

    // SQLITE_TRANSIENT просит SQLite скопировать текст, пока string_view ещё
    // действителен.
    int result = sqlite3_bind_text64(statement_, index, text, value.size(), SQLITE_TRANSIENT, SQLITE_UTF8);
    CheckResult(result);
}

void SqlQuery::Bind(
    const std::string& name,
    std::optional<std::int64_t> value) {
    if (value) {
        Bind(name, *value);
    } else {
        CheckResult(sqlite3_bind_null(statement_, ParameterIndex(name)));
    }
}

void SqlQuery::Bind(const std::string& name, std::optional<double> value) {
    int index = ParameterIndex(name);
    if (value) {
        CheckResult(sqlite3_bind_double(statement_, index, *value));
    } else {
        CheckResult(sqlite3_bind_null(statement_, index));
    }
}

void SqlQuery::Execute() {
    CheckResult(sqlite3_step(statement_), SQLITE_DONE);
}

std::int64_t SqlQuery::InsertAndGetId() {
    Execute();
    return sqlite3_last_insert_rowid(db_);
}

bool SqlQuery::Next() {
    int result = sqlite3_step(statement_);
    if (result == SQLITE_DONE) {
        return false;
    }
    CheckResult(result, SQLITE_ROW);

    // У всех строк результата одинаковый порядок столбцов.
    if (column_indexes_.empty()) {
        LoadColumnIndexes();
    }
    return true;
}

void SqlQuery::LoadColumnIndexes() {
    int count = sqlite3_column_count(statement_);
    for (int index = 0; index < count; ++index) {
        const char* name = sqlite3_column_name(statement_, index);
        if (!name) {
            throw std::runtime_error(sqlite3_errmsg(db_));
        }
        column_indexes_[name] = index;
    }
}

std::int64_t SqlQuery::Integer(const std::string& name) const {
    int index = column_indexes_.at(name);
    return sqlite3_column_int64(statement_, index);
}

std::string SqlQuery::Text(const std::string& name) const {
    int index = column_indexes_.at(name);
    const unsigned char* text = sqlite3_column_text(statement_, index);
    if (!text) {
        throw std::runtime_error("Expected text in column " + name);
    }

    // Копируем текст из памяти SQLite до перехода к следующей строке.
    int length = sqlite3_column_bytes(statement_, index);
    return std::string(reinterpret_cast<const char*>(text), length);
}

std::optional<std::int64_t> SqlQuery::OptionalInteger(
    const std::string& name) const {
    int index = column_indexes_.at(name);
    if (sqlite3_column_type(statement_, index) == SQLITE_NULL) {
        return std::nullopt;
    }
    return sqlite3_column_int64(statement_, index);
}

std::optional<double> SqlQuery::OptionalReal(const std::string& name) const {
    int index = column_indexes_.at(name);
    if (sqlite3_column_type(statement_, index) == SQLITE_NULL) {
        return std::nullopt;
    }
    return sqlite3_column_double(statement_, index);
}
