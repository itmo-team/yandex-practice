#pragma once

#include "contracts/fetch.h"
#include "contracts/source.h"

namespace prices {

    class Downloader {
        public:
            FetchResult Fetch(const Source& source);
    };

}  // namespace prices
