#pragma once

#include <string>

#include "contracts/ids.h"

namespace prices {

    struct Source {
        public:
            SourceId id;
            std::string url;
            std::string city;
            std::string company_group;
            std::string discovery_method;
    };

}  // namespace prices
