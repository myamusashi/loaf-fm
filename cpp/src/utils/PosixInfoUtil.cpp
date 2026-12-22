#include "PosixInfoUtil.hpp"

#include <fcntl.h>
#include <grp.h>
#include <pwd.h>
#include <sys/stat.h>

#include <array>
#include <ctime>
#include <format>
#include <utility>
#include <vector>

namespace loaf {

    std::string posixUserName(std::uint32_t uid) {
        std::vector<char> buf(4096);
        struct passwd     pw{};
        struct passwd*    out = nullptr;
        if (::getpwuid_r(uid, &pw, buf.data(), buf.size(), &out) == 0 && out != nullptr && pw.pw_name != nullptr)
            return pw.pw_name;
        return std::to_string(uid);
    }

    std::string posixGroupName(std::uint32_t gid) {
        std::vector<char> buf(4096);
        struct group      gr{};
        struct group*     out = nullptr;
        if (::getgrgid_r(gid, &gr, buf.data(), buf.size(), &out) == 0 && out != nullptr && gr.gr_name != nullptr)
            return gr.gr_name;
        return std::to_string(gid);
    }

    std::string formatLocalTimestamp(std::int64_t secs) {
        if (secs <= 0)
            return {};
        const auto t = static_cast<std::time_t>(secs);
        std::tm    tm{};
        if (::localtime_r(&t, &tm) == nullptr)
            return {};
        return std::format("{:04d}-{:02d}-{:02d} {:02d}:{:02d}", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min);
    }

    std::string formatPermissionBits(std::uint32_t mode) {
        static constexpr std::array<std::pair<std::uint32_t, char>, 9> kBits = {{
            {0400U, 'r'},
            {0200U, 'w'},
            {0100U, 'x'},
            {0040U, 'r'},
            {0020U, 'w'},
            {0010U, 'x'},
            {0004U, 'r'},
            {0002U, 'w'},
            {0001U, 'x'},
        }};
        std::string                                                    out;
        out.reserve(9);
        for (const auto& [mask, ch] : kBits)
            out.push_back((mode & mask) != 0 ? ch : '-');
        return out;
    }

    std::int64_t birthTimeSeconds(const std::filesystem::path& path) {
        struct statx sx{};
        if (::statx(AT_FDCWD, path.c_str(), AT_SYMLINK_NOFOLLOW, STATX_BTIME, &sx) == 0 && (sx.stx_mask & STATX_BTIME) != 0)
            return static_cast<std::int64_t>(sx.stx_btime.tv_sec);
        return 0;
    }

} // namespace loaf
