#pragma once

#include <cstdint>
#include <limits>
#include <string>

namespace loaf {

    struct SDateGroupContext {
        std::int64_t                           nowTs     = 0;
        std::int32_t                           year      = 1970;
        std::int32_t                           mon       = 1;
        std::int32_t                           mday      = 1;
        std::int32_t                           isoWday   = 4;
        std::int64_t                           civilDays = 0;

        [[nodiscard]] static SDateGroupContext create(std::int64_t nowTs = 0);
        [[nodiscard]] static SDateGroupContext fromCivil(std::int32_t year, std::int32_t mon, std::int32_t mday, std::int32_t isoWday, std::int64_t nowTs);
    };

    struct SDateBucketKey {
        std::int64_t order     = std::numeric_limits<std::int64_t>::max();
        bool         isUnknown = true;

        bool         operator==(const SDateBucketKey&) const = default;
    };

    struct SDateGroupInfo {
        std::string  label;
        std::int64_t order = 0;
    };

    [[nodiscard]] bool hasValidLocaltime(std::int64_t ts);

} // namespace loaf
