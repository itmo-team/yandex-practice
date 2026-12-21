#include "core/db/tables/page_snapshots/page_snapshots.h"

#include "core/db/sql_query.h"

prices::PageSnapshotId PageSnapshotsTable::Insert(const PageSnapshot& page) {
    SqlQuery query(db_, R"(
        INSERT INTO page_snapshots (source_id, url, downloaded_at, html_path)
        VALUES (:source_id, :url, :downloaded_at, :html_path)
    )");

    query.Bind("source_id", page.source_id);
    query.Bind("url", page.url);
    query.Bind("downloaded_at", page.downloaded_at);
    query.Bind("html_path", page.html_path);
    return query.InsertAndGetId();
}

std::optional<PageSnapshot> PageSnapshotsTable::Get(
    prices::PageSnapshotId id) const {
    SqlQuery query(db_, "SELECT * FROM page_snapshots WHERE id = :id");
    query.Bind("id", id);

    if (!query.Next()) {
        return std::nullopt;
    }

    PageSnapshot page;
    page.id = id;
    page.source_id = query.Text("source_id");
    page.url = query.Text("url");
    page.downloaded_at = query.Text("downloaded_at");
    page.html_path = query.Text("html_path");
    return page;
}
