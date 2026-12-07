#include "ArchiveEntries.hpp"

#include "../../core/Util.hpp"
#include "../file/FileClassifier.hpp"
#include "../file/FileFilter.hpp"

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

} // namespace loaf
