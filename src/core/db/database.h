#pragma once

#include <sqlite3.h>

#include <cstdint>
#include <filesystem>
#include <functional>

#include "core/db/tables/dataset_snapshots/dataset_snapshots.h"
#include "core/db/tables/group_stats/group_stats.h"
#include "core/db/tables/offers/offers.h"
#include "core/db/tables/page_errors/page_errors.h"
#include "core/db/tables/page_snapshots/page_snapshots.h"
#include "core/db/tables/raw_offers/raw_offers.h"
#include "core/db/tables/state/state.h"

class Database {
    private:
        static sqlite3* Open(const std::filesystem::path& path);
        sqlite3* db_;

    public:
        explicit Database(const std::filesystem::path& path)
            : db_(Open(path)) {}
        ~Database();

        Database(const Database&) = delete;
        Database& operator=(const Database&) = delete;

        std::int64_t DataVersion() const;
        void Transaction(const std::function<void()>& action);

        PageSnapshotsTable page_snapshots{db_};
        RawOffersTable row_offers{db_};
        DatasetSnapshotsTable dataset_snapshots{db_};
        OffersTable offers{db_};
        GroupStatsTable group_stats{db_};
        PageErrorsTable page_errors{db_};
        StateTable state{db_};
};
