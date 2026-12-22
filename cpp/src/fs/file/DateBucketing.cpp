#include "DateBucketing.hpp"

#include "Sorter.hpp"

#include <algorithm>
#include <array>
#include <ctime>
#include <format>
#include <optional>

namespace loaf {
    namespace {

        std::optional<std::tm> checkedLocaltime(std::int64_t ts) {
            if (ts == 0)
                return std::nullopt;
            const auto t = static_cast<std::time_t>(ts);
            std::tm    tm{};
            if (::localtime_r(&t, &tm) == nullptr)
                return std::nullopt;
            return tm;
        }

        struct SComputedDateBucket {
            SDateBucketKey         key;
            std::optional<std::tm> tm;
        };

        [[nodiscard]] SComputedDateBucket computeDateBucket(std::int64_t ts, const SDateGroupContext& ctx) {
            const auto tm = checkedLocaltime(ts);
            if (!tm.has_value())
                return {};

            const std::int32_t year      = tm->tm_year + 1900;
            const std::int32_t mon       = tm->tm_mon + 1;
            const std::int32_t mday      = tm->tm_mday;
            const std::int64_t civilDays = CFileSorter::daysFromCivil(year, static_cast<std::uint32_t>(mon), static_cast<std::uint32_t>(mday));
            const std::int64_t daysDiff  = ctx.civilDays - civilDays;

            std::int64_t       order = 0;
            if (daysDiff < 0)
                order = -1;
            else if (daysDiff == 0)
                order = 0;
            else if (daysDiff == 1)
                order = 1;
            else if (daysDiff < ctx.isoWday)
                order = 2;
            else if (daysDiff < ctx.isoWday + 7)
                order = 3;
            else if (year == ctx.year && mon == ctx.mon)
                order = 4;
            else {
                const std::int64_t monthsAgo = (static_cast<std::int64_t>(ctx.year) * 12 + ctx.mon) - (static_cast<std::int64_t>(year) * 12 + mon);
                order                        = 10 + std::max<std::int64_t>(0, monthsAgo);
            }

            return {SDateBucketKey{order, false}, tm};
        }

        std::string formatMonthYear(const std::tm& tm) {
            std::array<char, 64> buf{};
            const std::size_t    len = std::strftime(buf.data(), buf.size(), "%B %Y", &tm);
            if (len > 0)
                return std::string(buf.data(), len);
            static constexpr std::array<const char*, 12> kMonths = {
                "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December",
            };
            const int idx = std::clamp(tm.tm_mon, 0, 11);
            return std::format("{} {}", kMonths[static_cast<std::size_t>(idx)], tm.tm_year + 1900);
        }

        [[nodiscard]] std::string labelFromDateBucket(const SComputedDateBucket& bucket) {
            if (bucket.key.isUnknown || !bucket.tm.has_value())
                return "Unknown date";
            switch (bucket.key.order) {
                case -1: return "Future";
                case 0: return "Today";
                case 1: return "Yesterday";
                case 2: return "Earlier this week";
                case 3: return "Last week";
                case 4: return "Earlier this month";
                default: return formatMonthYear(*bucket.tm);
            }
        }

    } // namespace

    bool hasValidLocaltime(std::int64_t ts) {
        return checkedLocaltime(ts).has_value();
    }

    SDateGroupContext SDateGroupContext::create(std::int64_t nowTs) {
        const std::int64_t now  = (nowTs != 0) ? nowTs : static_cast<std::int64_t>(std::time(nullptr));
        const auto         tNow = static_cast<std::time_t>(now);
        std::tm            tmNow{};
        if (::localtime_r(&tNow, &tmNow) == nullptr)
            return fromCivil(1970, 1, 1, 4, now);
        const std::int32_t year    = tmNow.tm_year + 1900;
        const std::int32_t mon     = tmNow.tm_mon + 1;
        const std::int32_t mday    = tmNow.tm_mday;
        const std::int32_t isoWday = (tmNow.tm_wday == 0) ? 7 : tmNow.tm_wday;
        return fromCivil(year, mon, mday, isoWday, now);
    }

    SDateGroupContext SDateGroupContext::fromCivil(std::int32_t year, std::int32_t mon, std::int32_t mday, std::int32_t isoWday, std::int64_t nowTs) {
        return SDateGroupContext{
            nowTs, year, mon, mday, isoWday, CFileSorter::daysFromCivil(year, static_cast<std::uint32_t>(mon), static_cast<std::uint32_t>(mday)),
        };
    }

    std::int64_t CFileSorter::daysFromCivil(std::int32_t y, std::uint32_t m, std::uint32_t d) {
        y -= (m <= 2U) ? 1 : 0;
        const std::int32_t  era = (y >= 0 ? y : y - 399) / 400;
        const std::uint32_t yoe = static_cast<std::uint32_t>(y - era * 400);
        const std::uint32_t doy = (153U * (m > 2U ? m - 3U : m + 9U) + 2U) / 5U + d - 1U;
        const std::uint32_t doe = yoe * 365U + yoe / 4U - yoe / 100U + doy;
        return static_cast<std::int64_t>(era) * 146097LL + static_cast<std::int64_t>(doe) - 719468LL;
    }

    SDateBucketKey CFileSorter::dateBucketKey(std::int64_t ts, const SDateGroupContext& ctx) {
        return computeDateBucket(ts, ctx).key;
    }

    std::string CFileSorter::dateGroupLabel(std::int64_t ts, const SDateGroupContext& ctx) {
        return labelFromDateBucket(computeDateBucket(ts, ctx));
    }

    SDateGroupInfo CFileSorter::dateGroupInfo(std::int64_t ts, std::int64_t nowTs) {
        const auto ctx    = SDateGroupContext::create(nowTs);
        const auto bucket = computeDateBucket(ts, ctx);
        return {labelFromDateBucket(bucket), bucket.key.order};
    }

    std::strong_ordering CFileSorter::compareDateGroupKeys(SDateBucketKey a, SDateBucketKey b, bool ascending) {
        if (a.isUnknown && b.isUnknown)
            return std::strong_ordering::equal;
        if (a.isUnknown)
            return std::strong_ordering::greater;
        if (b.isUnknown)
            return std::strong_ordering::less;
        const auto cmp = a.order <=> b.order;
        return ascending ? cmp : (0 <=> cmp);
    }

} // namespace loaf
