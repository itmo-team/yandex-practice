#include "core/db/tables/page_errors/page_errors.h"

#include "core/db/sql_query.h"

void PageErrorsTable::Insert(const PageError& error) {
    SqlQuery query(db_, R"(
        INSERT INTO page_errors (run_id, url, stage, attempt, occurred_at, reason)
        VALUES (:run_id, :url, :stage, :attempt, :occurred_at, :reason)
    )");

    query.Bind("run_id", error.run_id);
    query.Bind("url", error.url);
    query.Bind("stage", error.stage);
    query.Bind("attempt", error.attempt);
    query.Bind("occurred_at", error.occurred_at);
    query.Bind("reason", error.reason);
    query.Execute();
}

std::vector<PageError> PageErrorsTable::GetByRun(std::int64_t run_id) const {
    SqlQuery query(db_, R"(
        SELECT * FROM page_errors WHERE run_id = :run_id ORDER BY id
    )");

    query.Bind("run_id", run_id);

    std::vector<PageError> errors;
    while (query.Next()) {
        PageError& error = errors.emplace_back();
        error.run_id = run_id;
        error.url = query.Text("url");
        error.stage = query.Text("stage");
        error.attempt = static_cast<int>(query.Integer("attempt"));
        error.occurred_at = query.Text("occurred_at");
        error.reason = query.Text("reason");
    }
    return errors;
}
