#pragma once

#include <sqlite3.h>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

class SqlQuery {
    public:
        SqlQuery(sqlite3* db, const char* sql);
        ~SqlQuery();

        SqlQuery(const SqlQuery&) = delete;
        SqlQuery& operator=(const SqlQuery&) = delete;

        // Параметры запроса. Для :id передаём "id", пустой optional даёт SQL
        // NULL.
        void Bind(const std::string& name, std::int64_t value);
        void Bind(const std::string& name, std::string_view value);
        void Bind(const std::string& name, std::optional<std::int64_t> value);
        void Bind(const std::string& name, std::optional<double> value);

        void Execute();
        std::int64_t InsertAndGetId();

        // Для SELECT вызываем Next() сразу после Bind(). Когда строк нет,
        // вернётся false.
        bool Next();

        // Столбцы текущей строки доступны после успешного Next().
        std::int64_t Integer(const std::string& name) const;
        std::string Text(const std::string& name) const;
        std::optional<std::int64_t> OptionalInteger(
            const std::string& name) const;
        std::optional<double> OptionalReal(const std::string& name) const;

    private:
        int ParameterIndex(const std::string& name) const;
        void LoadColumnIndexes();
        void CheckResult(int result, int expected = SQLITE_OK) const;

        sqlite3* db_;
        sqlite3_stmt* statement_ = nullptr;
        std::unordered_map<std::string, int> column_indexes_;
};
