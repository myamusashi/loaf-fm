#include "Entries.hpp"

#include "../../core/Util.hpp"
#include "../file/Classifier.hpp"
#include "../file/Filter.hpp"

#include <cctype>
#include <charconv>
#include <format>
#include <functional>
#include <unordered_set>
#include <utility>

namespace loaf {

    namespace {

        constexpr std::string_view kArchiveScheme = "archive://";

    } // namespace

    std::vector<SArchiveListEntry> withImpliedArchiveDirs(std::vector<SArchiveListEntry> entries) {
        std::unordered_set<std::string, SStringHash, std::equal_to<>> existing;
        existing.reserve(entries.size());
        for (const auto& e : entries)
            existing.insert(e.path);

        std::vector<SArchiveListEntry> extra;
        for (const auto& e : entries) {
            std::string_view cur(e.path);
            while (!cur.empty() && cur.back() == '/')
                cur.remove_suffix(1);
            for (;;) {
                const std::size_t slash = cur.rfind('/');
                if (slash == std::string_view::npos)
                    break;
                cur = cur.substr(0, slash);
                if (cur.empty())
                    break;
                if (existing.contains(cur))
                    continue;
                std::string dirStr(cur);
                existing.insert(dirStr);
                extra.push_back(SArchiveListEntry{std::move(dirStr), true, 0, {}});
            }
        }
        entries.reserve(entries.size() + extra.size());
        for (auto& d : extra)
            entries.push_back(std::move(d));
        return entries;
    }

    std::vector<SFileEntry> archiveChildren(const std::filesystem::path& archiveFile, std::string_view innerDir, std::span<const SArchiveListEntry> entries) {
        std::string prefix(innerDir);
        while (!prefix.empty() && prefix.back() == '/')
            prefix.pop_back();
        if (!prefix.empty())
            prefix.push_back('/');

        const std::string       archiveStr = archiveFile.string();
        std::vector<SFileEntry> out;
        for (const auto& e : entries) {
            std::string_view p(e.path);
            while (!p.empty() && p.back() == '/')
                p.remove_suffix(1);
            if (!prefix.empty()) {
                if (!p.starts_with(prefix))
                    continue;
                p.remove_prefix(prefix.size());
            }
            if (p.empty() || p.find('/') != std::string_view::npos)
                continue;

            const auto cls       = CFileClassifier::classify(p, e.isDir);
            const auto entryPath = std::format("{}{}#{}", kArchiveScheme, archiveStr, e.path);
            const auto nameStr   = std::string(p);
            out.push_back(SFileEntry{
                nameStr,
                CFileFilter::lowerFilter(nameStr),
                entryPath,
                e.isDir,
                false,
                nameStr.starts_with('.'),
                e.isDir ? 0ULL : e.size,
                0,
                cls.icon,
                cls.systemIcon,
                cls.category,
                false,
                {},
                nameStr,
            });
        }
        return out;
    }

    std::vector<SArchiveListEntry> parse7zArchiveListing(std::string_view output) {
        std::vector<SArchiveListEntry> out;
        bool                           inBlock = false;
        SArchiveListEntry              cur;
        bool                           hasPath = false;

        auto                           flush = [&]() {
            if (hasPath && !cur.path.empty()) {
                while (cur.path.starts_with("./"))
                    cur.path.erase(0, 2);
                while (!cur.path.empty() && cur.path.back() == '/')
                    cur.path.pop_back();
                if (!cur.path.empty())
                    out.push_back(std::move(cur));
            }
            cur     = SArchiveListEntry{};
            hasPath = false;
        };

        std::size_t pos = 0;
        while (pos < output.size()) {
            const std::size_t nl   = output.find('\n', pos);
            std::string_view  line = (nl == std::string_view::npos) ? output.substr(pos) : output.substr(pos, nl - pos);
            pos                    = (nl == std::string_view::npos) ? output.size() : nl + 1;
            while (!line.empty() && (line.back() == '\r' || line.back() == '\n'))
                line.remove_suffix(1);
            if (line == "----------") {
                inBlock = true;
                continue;
            }
            if (!inBlock)
                continue;
            if (line.empty()) {
                flush();
                continue;
            }
            if (line.starts_with("Path = ")) {
                flush();
                cur.path.assign(line.substr(7));
                hasPath = true;
            } else if (line.starts_with("Folder = ")) {
                cur.isDir = (line.substr(9) == "+");
            } else if (line.starts_with("Attributes = ")) {
                if (line.substr(13).starts_with('D'))
                    cur.isDir = true;
            } else if (line.starts_with("Size = ")) {
                std::uint64_t          sz = 0;
                const std::string_view v  = line.substr(7);
                if (std::from_chars(v.data(), v.data() + v.size(), sz).ec == std::errc{})
                    cur.size = sz;
            } else if (line.starts_with("Modified = ")) {
                cur.modified.assign(line.substr(11));
            }
        }
        flush();
        return withImpliedArchiveDirs(std::move(out));
    }

    std::vector<SArchiveListEntry> parseTarArchiveListing(std::string_view output) {
        std::vector<SArchiveListEntry> out;
        std::size_t                    pos = 0;
        while (pos < output.size()) {
            const std::size_t nl   = output.find('\n', pos);
            std::string_view  line = (nl == std::string_view::npos) ? output.substr(pos) : output.substr(pos, nl - pos);
            pos                    = (nl == std::string_view::npos) ? output.size() : nl + 1;
            if (!line.empty() && line.back() == '\r')
                line.remove_suffix(1);
            if (line.empty())
                continue;
            // Format: perms owner/group size YYYY-MM-DD HH:MM[:SS] path [-> link]
            std::string_view       rest    = line;
            const std::string_view perms   = nextWsToken(rest);
            const std::string_view owner   = nextWsToken(rest);
            const std::string_view sizeStr = nextWsToken(rest);
            const std::string_view dateStr = nextWsToken(rest);
            const std::string_view timeStr = nextWsToken(rest);
            if (perms.empty() || owner.empty() || sizeStr.empty() || dateStr.empty() || timeStr.empty())
                continue;

            while (!rest.empty() && std::isspace(static_cast<unsigned char>(rest.front())) != 0)
                rest.remove_prefix(1);
            if (perms.starts_with('l')) {
                if (const std::size_t arrow = rest.find(" -> "); arrow != std::string_view::npos)
                    rest = rest.substr(0, arrow);
            }
            while (rest.starts_with("./"))
                rest.remove_prefix(2);
            while (!rest.empty() && rest.back() == '/')
                rest.remove_suffix(1);
            if (rest.empty())
                continue;

            std::uint64_t size = 0;
            (void)std::from_chars(sizeStr.data(), sizeStr.data() + sizeStr.size(), size);
            const bool  isDir = perms.front() == 'd';
            std::string modified;
            modified.reserve(dateStr.size() + 1U + timeStr.size());
            modified.append(dateStr);
            modified.push_back(' ');
            modified.append(timeStr);
            out.push_back(SArchiveListEntry{std::string(rest), isDir, size, std::move(modified)});
        }
        return out;
    }

} // namespace loaf
