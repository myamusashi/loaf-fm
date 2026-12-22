#include "SearchService.hpp"

#include "../utils/MountUtil.hpp"
#include "../utils/UriUtil.hpp"
#include "../core/Util.hpp"
#include "file/Filter.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <deque>
#include <fstream>
#include <string_view>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unordered_set>

namespace loaf {

    namespace {

        constexpr std::array<std::string_view, 9> kNoiseDirs = {
            ".git", "node_modules", "target", ".cache", ".direnv", "__pycache__", ".npm", ".cargo", ".rustup",
        };

        struct SDevInoHash {
            std::size_t operator()(const std::pair<dev_t, ino_t>& p) const noexcept {
                const std::size_t h1 = std::hash<dev_t>{}(p.first);
                const std::size_t h2 = std::hash<ino_t>{}(p.second);
                return h1 ^ (h2 + 0x9e3779b97f4a7c15ULL + (h1 << 6U) + (h1 >> 2U));
            }
        };

        std::string_view nextToken(std::string_view& sv) noexcept {
            while (!sv.empty() && sv.front() == ' ')
                sv.remove_prefix(1);
            const std::size_t sp  = sv.find(' ');
            const auto        tok = (sp == std::string_view::npos) ? sv : sv.substr(0, sp);
            sv                    = (sp == std::string_view::npos) ? std::string_view{} : sv.substr(sp + 1);
            return tok;
        }

        std::unordered_set<dev_t> excludedDevices() {
            std::unordered_set<dev_t> out;
            std::ifstream             in("/proc/self/mountinfo");
            std::string               line;
            while (std::getline(in, line)) {
                const std::string_view lv(line);
                const std::size_t      sep = lv.find(" - ");
                if (sep == std::string_view::npos)
                    continue;
                std::string_view pre = lv.substr(0, sep);
                if (nextToken(pre).empty() || nextToken(pre).empty())
                    continue;
                const std::string_view majorMinor = nextToken(pre);
                const std::size_t      colon      = majorMinor.find(':');
                if (colon == std::string_view::npos)
                    continue;

                std::string_view       post = lv.substr(sep + 3);
                const std::string_view fs   = nextToken(post);
                if (fs.empty())
                    continue;

                const bool isRemote  = isRemoteFilesystem(fs);
                const bool isVirtual = isVirtualFilesystem(fs) && fs != "tmpfs";
                if (!isRemote && !isVirtual)
                    continue;

                unsigned int maj = 0;
                unsigned int min = 0;
                const auto   r1  = std::from_chars(majorMinor.data(), majorMinor.data() + colon, maj);
                const auto   r2  = std::from_chars(majorMinor.data() + colon + 1, majorMinor.data() + majorMinor.size(), min);
                if (r1.ec == std::errc{} && r2.ec == std::errc{})
                    out.insert(makedev(maj, min));
            }
            return out;
        }

        bool fileContains(const std::filesystem::path& path, std::string_view needleLower, std::uint64_t size) {
            if (size == 0 || size > 4ULL * 1024 * 1024 || needleLower.empty())
                return false;
            std::ifstream in(path, std::ios::binary);
            if (!in)
                return false;
            std::string buf(static_cast<std::size_t>(size), '\0');
            in.read(buf.data(), static_cast<std::streamsize>(buf.size()));
            const std::size_t got = static_cast<std::size_t>(in.gcount());
            buf.resize(got);
            const std::size_t checkLen = std::min<std::size_t>(got, 8192);
            if (std::string_view(buf).substr(0, checkLen).find('\0') != std::string_view::npos)
                return false;
            const std::string low = CFileFilter::lowerFilter(buf);
            return low.find(needleLower) != std::string::npos;
        }

    } // namespace

    std::size_t CSearchService::run(const SSearchQuery& query, std::function_ref<bool()> cancelled, std::function_ref<void(std::vector<SFileEntry>)> onBatch) {
        const std::string needle = CFileFilter::lowerFilter(query.text);
        if (needle.empty())
            return 0;

        const auto                                                excluded = excludedDevices();
        std::vector<SFileEntry>                                   batch;
        std::size_t                                               total    = 0;
        auto                                                      lastEmit = std::chrono::steady_clock::now();
        std::deque<std::pair<std::filesystem::path, std::size_t>> queue;
        queue.emplace_back(query.root, 0);
        std::unordered_set<std::pair<dev_t, ino_t>, SDevInoHash> visitedDirs;
        const std::unordered_set<std::string>                    emptyHidden;

        std::size_t                                              visitedSinceYield = 0;
        while (!queue.empty()) {
            if (cancelled() || workerStopRequested() || total >= query.maxResults)
                break;
            auto [dir, depth] = std::move(queue.front());
            queue.pop_front();

            std::error_code ec;
            auto            it = std::filesystem::directory_iterator(dir, ec);
            if (ec)
                continue;
            const std::string dirStr = dir.string();
            while (!ec && it != std::filesystem::directory_iterator{}) {
                if (total >= query.maxResults || cancelled() || workerStopRequested())
                    break;
                if ((++visitedSinceYield % 256U) == 0U)
                    yieldToInteractive();
                const auto        entryPath = it->path();
                const std::string name      = entryPath.filename().string();
                it.increment(ec);
                if (!query.showHidden && name.starts_with('.') && !needle.starts_with('.'))
                    continue;

                struct stat lmeta{};
                if (::lstat(entryPath.c_str(), &lmeta) != 0)
                    continue;

                const std::string nameLower = CFileFilter::lowerFilter(name);
                const bool        nameHit   = nameLower.find(needle) != std::string::npos;

                if (S_ISDIR(lmeta.st_mode)) {
                    const bool isNoise = std::ranges::find(kNoiseDirs, name) != kNoiseDirs.end();
                    if (!isNoise && depth < 24 && !excluded.contains(lmeta.st_dev) && visitedDirs.insert({lmeta.st_dev, lmeta.st_ino}).second)
                        queue.emplace_back(entryPath, depth + 1);
                }

                const bool contentHit =
                    !nameHit && query.contents && S_ISREG(lmeta.st_mode) && lmeta.st_size >= 0 && fileContains(entryPath, needle, static_cast<std::uint64_t>(lmeta.st_size));
                if (nameHit || contentHit) {
                    if (auto item = CDirectoryScanner::entryFor(entryPath, name, emptyHidden); item.has_value()) {
                        item->detail = dirStr;
                        batch.push_back(std::move(*item));
                        ++total;
                    }
                }

                if (!batch.empty()) {
                    const auto now = std::chrono::steady_clock::now();
                    if ((now - lastEmit) >= std::chrono::milliseconds(150)) {
                        onBatch(std::move(batch));
                        batch.clear();
                        lastEmit = now;
                    }
                }
            }
        }

        if (!batch.empty() && !cancelled())
            onBatch(std::move(batch));
        return total;
    }

} // namespace loaf
