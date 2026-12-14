#include "DirectoryScanner.hpp"

#include "file/Classifier.hpp"

#include "qstring.h"

#include <cctype>
#include <dirent.h>
#include <fcntl.h>
#include <format>
#include <fstream>
#include <sys/stat.h>
#include <unordered_map>

namespace loaf {

    namespace {

        class CScopedDir {
          public:
            explicit CScopedDir(DIR* handle) noexcept : mHandle(handle) {}

            ~CScopedDir() {
                if (mHandle != nullptr)
                    (void)::closedir(mHandle);
            }

            CScopedDir(const CScopedDir&)                   = delete ("CScopedDir is non-copyable; DIR* handles cannot be duplicated");
            CScopedDir&        operator=(const CScopedDir&) = delete ("CScopedDir is non-copyable; DIR* handles cannot be duplicated");

            [[nodiscard]] DIR* get() const noexcept {
                return mHandle;
            }

          private:
            DIR* mHandle = nullptr;
        };

        [[nodiscard]] constexpr unsigned char toAsciiLower(unsigned char c) noexcept {
            return (c >= 'A' && c <= 'Z') ? static_cast<unsigned char>(c + ('a' - 'A')) : c;
        }

        std::string toLowerUtf8(std::string_view s) {
            bool allAscii = true;
            for (const char ch : s) {
                if (static_cast<unsigned char>(ch) >= 0x80U) {
                    allAscii = false;
                    break;
                }
            }
            if (allAscii) {
                std::string out(s.size(), '\0');
                for (std::size_t idx = 0; idx < s.size(); ++idx)
                    out[idx] = static_cast<char>(toAsciiLower(static_cast<unsigned char>(s[idx])));
                return out;
            }
            return QString::fromUtf8(s.data(), static_cast<qsizetype>(s.size())).toLower().toStdString();
        }

        std::unordered_set<std::string> dotHidden(const std::filesystem::path& dir) {
            std::unordered_set<std::string> out;
            std::ifstream                   in(dir / ".hidden");
            if (!in)
                return out;
            std::string line;
            while (std::getline(in, line)) {
                while (!line.empty() && std::isspace(static_cast<unsigned char>(line.back())) != 0)
                    line.pop_back();
                std::size_t start = 0;
                while (start < line.size() && std::isspace(static_cast<unsigned char>(line[start])) != 0)
                    ++start;
                if (start < line.size())
                    out.insert(line.substr(start));
            }
            return out;
        }

        TResult<void> scanEach(const std::filesystem::path& dir, std::function_ref<bool()> cancelled, std::function_ref<void(SFileEntry&&)> onEntry) {
            std::error_code ec;
            if (!std::filesystem::exists(dir, ec))
                return std::unexpected(SError{EErrorCode::NotFound, "directory not found"});
            if (!std::filesystem::is_directory(dir, ec))
                return std::unexpected(SError{EErrorCode::InvalidArgument, "not a directory"});

            CScopedDir dirHandle(::opendir(dir.c_str()));
            if (dirHandle.get() == nullptr)
                return std::unexpected(SError{EErrorCode::PermissionDenied, "cannot open directory"});

            const int   dirFd     = ::dirfd(dirHandle.get());
            const auto  hidden    = dotHidden(dir);
            std::string dirPrefix = dir.string();
            if (!dirPrefix.empty() && dirPrefix.back() != '/')
                dirPrefix.push_back('/');

            std::size_t seenCount = 0;
            while (const dirent* dent = ::readdir(dirHandle.get())) {
                if ((seenCount++ & 63U) == 0U && cancelled())
                    return std::unexpected(SError{EErrorCode::Cancelled, "cancelled"});

                const std::string_view name(dent->d_name);
                if (name == "." || name == "..")
                    continue;

                struct stat lmeta{};
                if (::fstatat(dirFd, dent->d_name, &lmeta, AT_SYMLINK_NOFOLLOW) != 0)
                    continue;

                const bool  isSymlink = S_ISLNK(lmeta.st_mode);
                struct stat meta      = lmeta;
                if (isSymlink) {
                    struct stat target{};
                    if (::fstatat(dirFd, dent->d_name, &target, 0) == 0)
                        meta = target;
                }

                const bool            isDir = S_ISDIR(meta.st_mode);
                const SClassifyResult cls   = CFileClassifier::classify(name, isDir);
                std::string           nameStr(name);
                std::string           fullPath;
                fullPath.reserve(dirPrefix.size() + name.size());
                fullPath.append(dirPrefix);
                fullPath.append(name);

                const bool isHidden = name.starts_with('.') || (!hidden.empty() && hidden.contains(nameStr));
                onEntry(SFileEntry{
                    nameStr,
                    toLowerUtf8(name),
                    std::move(fullPath),
                    isDir,
                    isSymlink,
                    isHidden,
                    isDir ? 0ULL : static_cast<std::uint64_t>(meta.st_size),
                    static_cast<std::int64_t>(meta.st_mtime),
                    cls.icon,
                    cls.systemIcon,
                    cls.category,
                    cls.thumbable,
                    {},
                    std::move(nameStr),
                });
            }
            return {};
        }

    } // namespace

    std::optional<SFileEntry> CDirectoryScanner::entryFor(const std::filesystem::path& path, std::string_view name, const std::unordered_set<std::string>& hiddenNames) {
        struct stat lmeta{};
        if (::lstat(path.c_str(), &lmeta) != 0)
            return std::nullopt;
        const bool  isSymlink = S_ISLNK(lmeta.st_mode);
        struct stat meta      = lmeta;
        if (isSymlink) {
            struct stat target{};
            if (::stat(path.c_str(), &target) == 0)
                meta = target;
        }
        const bool            isDir = S_ISDIR(meta.st_mode);
        const SClassifyResult cls   = CFileClassifier::classify(name, isDir);
        const std::string     nameStr(name);
        return SFileEntry{
            nameStr,
            toLowerUtf8(name),
            path.string(),
            isDir,
            isSymlink,
            name.starts_with('.') || hiddenNames.contains(nameStr),
            isDir ? 0ULL : static_cast<std::uint64_t>(meta.st_size),
            static_cast<std::int64_t>(meta.st_mtime),
            cls.icon,
            cls.systemIcon,
            cls.category,
            cls.thumbable,
            {},
            nameStr,
        };
    }

    TResult<std::vector<SFileEntry>> CDirectoryScanner::scan(const std::filesystem::path& dir, std::function_ref<bool()> cancelled) {
        std::vector<SFileEntry> out;
        out.reserve(256);
        auto res = scanEach(dir, cancelled, [&](SFileEntry&& entry) { out.push_back(std::move(entry)); });
        if (!res.has_value())
            return std::unexpected(res.error());
        return out;
    }

    TResult<std::vector<EntryPtr>> CDirectoryScanner::scanShared(const std::filesystem::path& dir, std::function_ref<bool()> cancelled) {
        return scanShared(dir, cancelled, [](SFileEntry&) {});
    }

    TResult<std::vector<EntryPtr>> CDirectoryScanner::scanShared(const std::filesystem::path& dir, std::function_ref<bool()> cancelled,
                                                                 std::function_ref<void(SFileEntry&)> transform) {
        std::vector<EntryPtr> out;
        out.reserve(256);
        auto res = scanEach(dir, cancelled, [&](SFileEntry&& entry) {
            transform(entry);
            out.push_back(std::make_shared<const SFileEntry>(std::move(entry)));
        });
        if (!res.has_value())
            return std::unexpected(res.error());
        return out;
    }

    std::vector<SFileEntry> CDirectoryScanner::entriesForPaths(std::span<const std::filesystem::path> paths) {
        const std::unordered_set<std::string> empty;
        std::vector<SFileEntry>               out;
        out.reserve(paths.size());
        for (const auto& p : paths) {
            const std::string name = p.filename().string();
            if (name.empty())
                continue;
            if (auto entry = entryFor(p, name, empty); entry.has_value()) {
                entry->detail = p.parent_path().string();
                out.push_back(std::move(*entry));
            }
        }
        return out;
    }

    void CDirectoryScanner::disambiguate(std::span<SFileEntry> entries) {
        std::unordered_map<std::string_view, std::size_t> counts;
        counts.reserve(entries.size());
        for (const auto& e : entries)
            counts[e.name] += 1;
        for (auto& e : entries) {
            if (counts[e.name] > 1) {
                const std::string parent = std::filesystem::path(e.path).parent_path().filename().string();
                e.displayName            = std::format("{}/{}", parent, e.name);
            }
        }
    }

    void CDirectoryScanner::disambiguateShared(std::span<EntryPtr> entries) {
        std::unordered_map<std::string, std::size_t> counts;
        counts.reserve(entries.size());
        for (const auto& e : entries)
            counts[e->name] += 1;
        for (auto& e : entries) {
            if (counts[e->name] <= 1 || e->displayName != e->name)
                continue;
            const std::string parent = std::filesystem::path(e->path).parent_path().filename().string();
            auto              copy   = std::make_shared<SFileEntry>(*e);
            copy->displayName        = std::format("{}/{}", parent, e->name);
            e                        = std::move(copy);
        }
    }

} // namespace loaf
