#pragma once

namespace db_detail {
    inline constexpr char kSchema[] = R"sql(
        PRAGMA foreign_keys = ON;
        BEGIN;

        CREATE TABLE IF NOT EXISTS page_snapshots (
            id INTEGER PRIMARY KEY,
            source_id TEXT NOT NULL,
            url TEXT NOT NULL,
            downloaded_at TEXT NOT NULL,
            html_path TEXT NOT NULL
        );

        CREATE TABLE IF NOT EXISTS raw_offers (
            id INTEGER PRIMARY KEY,
            run_id INTEGER NOT NULL,
            page_snapshot_id INTEGER NOT NULL REFERENCES page_snapshots(id),
            local_key TEXT NOT NULL,
            operation TEXT NOT NULL,
            price TEXT NOT NULL,
            unit TEXT NOT NULL,
            conditions TEXT NOT NULL
        );
        CREATE INDEX IF NOT EXISTS raw_offers_by_page ON raw_offers(page_snapshot_id);

        CREATE TABLE IF NOT EXISTS dataset_snapshots (
            id INTEGER PRIMARY KEY,
            created_at TEXT NOT NULL,
            rules_version TEXT NOT NULL
        );

        -- One pointer lets us switch the published snapshot in a single statement.
        CREATE TABLE IF NOT EXISTS published_snapshot (
            slot INTEGER PRIMARY KEY CHECK (slot = 1),
            snapshot_id INTEGER NOT NULL REFERENCES dataset_snapshots(id)
        );

        CREATE TABLE IF NOT EXISTS offers (
            dataset_snapshot_id INTEGER NOT NULL REFERENCES dataset_snapshots(id),
            source_id TEXT NOT NULL,
            local_key TEXT NOT NULL,
            raw_offer_id INTEGER NOT NULL REFERENCES raw_offers(id),
            company_group TEXT NOT NULL,
            city TEXT NOT NULL,
            operation TEXT NOT NULL,
            unit TEXT NOT NULL,
            price_type INTEGER NOT NULL,
            composition TEXT NOT NULL,
            lower_kopecks INTEGER,
            upper_kopecks INTEGER,
            parts_status INTEGER NOT NULL, parts_kopecks INTEGER,
            visit_status INTEGER NOT NULL, visit_kopecks INTEGER,
            diagnostics_status INTEGER NOT NULL, diagnostics_kopecks INTEGER,
            dismantling_status INTEGER NOT NULL, dismantling_kopecks INTEGER,
            min_order_status INTEGER NOT NULL, min_order_kopecks INTEGER,
            surcharge_status INTEGER NOT NULL, surcharge_kopecks INTEGER,
            PRIMARY KEY (dataset_snapshot_id, source_id, local_key)
        );

        CREATE TABLE IF NOT EXISTS group_stats (
            dataset_snapshot_id INTEGER NOT NULL REFERENCES dataset_snapshots(id),
            city TEXT NOT NULL,
            operation TEXT NOT NULL,
            unit TEXT NOT NULL,
            price_type INTEGER NOT NULL,
            composition TEXT NOT NULL,
            offer_count INTEGER NOT NULL,
            company_count INTEGER NOT NULL,
            median_kopecks REAL,
            p25_kopecks REAL,
            p75_kopecks REAL,
            PRIMARY KEY (dataset_snapshot_id, city, operation, unit, price_type, composition)
        );

        CREATE TABLE IF NOT EXISTS page_errors (
            id INTEGER PRIMARY KEY,
            run_id INTEGER NOT NULL,
            url TEXT NOT NULL,
            stage TEXT NOT NULL,
            attempt INTEGER NOT NULL,
            occurred_at TEXT NOT NULL,
            reason TEXT NOT NULL
        );
        CREATE INDEX IF NOT EXISTS page_errors_by_run ON page_errors(run_id);

        CREATE TABLE IF NOT EXISTS state (
            run_id INTEGER NOT NULL,
            stage TEXT NOT NULL,
            page_snapshot_id INTEGER REFERENCES page_snapshots(id),
            dataset_snapshot_id INTEGER REFERENCES dataset_snapshots(id),
            CHECK ((page_snapshot_id IS NULL) != (dataset_snapshot_id IS NULL)),
            UNIQUE (run_id, stage, page_snapshot_id),
            UNIQUE (run_id, stage, dataset_snapshot_id)
        );

        COMMIT;
    )sql";
}  // namespace db_detail
