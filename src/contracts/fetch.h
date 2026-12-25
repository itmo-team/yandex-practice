#pragma once

#include <optional>
#include <string>

#include "contracts/source.h"

namespace prices {

    enum class FetchStatus {
        kFetched,
        kUnavailable,
    };

    struct FetchResult {
        public:
            Source source;
            FetchStatus status{FetchStatus::kUnavailable};
            std::string attempted_at_utc;
            std::optional<int> http_status;
            std::string html;
            std::string error;
    };

}  // namespace prices
