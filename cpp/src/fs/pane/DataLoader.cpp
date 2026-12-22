#include "DataLoader.hpp"

#include "../../core/Util.hpp"
#include "../../desktop/CustomIconStore.hpp"
#include "../../desktop/xdg/CollectionsStore.hpp"
#include "../../network/adb/Service.hpp"
#include "../../network/mtp/KmtpClient.hpp"
#include "../archive/Entries.hpp"
#include "../archive/Service.hpp"
#include "../DirectoryScanner.hpp"
#include "../file/Classifier.hpp"
#include "../file/Filter.hpp"
#include "../SearchService.hpp"
#include "../TrashService.hpp"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <sys/stat.h>
#include <unordered_map>

namespace loaf {
    namespace {

        void applyCustomIcon(SFileEntry& entry, const std::unordered_map<std::string, std::string>& customMap) {
            if (customMap.empty())
                return;
            const auto it = customMap.find(entry.path);
            if (it == customMap.end())
                return;
            if (it->second.starts_with('{')) {
                entry.customIconSpec = it->second;
            } else if (it->second.starts_with('/')) {
                std::error_code ec;
                if (std::filesystem::is_regular_file(it->second, ec) && !ec)
                    entry.customIconImage = it->second;
            }
        }

        std::optional<SFileEntry> entryFromPath(const std::filesystem::path& path, std::string detail = {}) {
            struct stat st{};
            if (::lstat(path.c_str(), &st) != 0)
                return std::nullopt;
            const bool    isSymlink = S_ISLNK(st.st_mode);
            bool          isDir     = S_ISDIR(st.st_mode);
            std::uint64_t size      = static_cast<std::uint64_t>(st.st_size);
            if (isSymlink) {
                struct stat targetSt{};
                if (::stat(path.c_str(), &targetSt) == 0) {
                    isDir = S_ISDIR(targetSt.st_mode);
                    size  = static_cast<std::uint64_t>(targetSt.st_size);
                }
            }
            const std::string name = path.filename().string();
            const auto        cls  = CFileClassifier::classify(name, isDir);
            return SFileEntry{
                name,
                CFileFilter::lowerFilter(name),
                path.string(),
                isDir,
                isSymlink,
                name.starts_with('.'),
                isDir ? 0ULL : size,
                static_cast<std::int64_t>(st.st_mtim.tv_sec),
                cls.icon,
                cls.systemIcon,
                cls.category,
                cls.thumbable,
                std::move(detail),
                name,
            };
        }

    } // namespace

    void CPaneDataLoader::startSearch(const SPaneLocation& loc, bool showHidden, TCancelPredicate cancelled, TSearchCallback onDone) {
        runBulk([loc, showHidden, cancelled = std::move(cancelled), onDone = std::move(onDone)]() mutable {
            const auto            customMap = CCustomIconStore::snapshot();
            std::vector<EntryPtr> collected;
            const SSearchQuery    q{loc.query, loc.path, showHidden, loc.searchContents, 1000};
            (void)CSearchService::run(q, cancelled, [&](std::vector<SFileEntry> batch) {
                collected.reserve(collected.size() + batch.size());
                for (auto& e : batch) {
                    applyCustomIcon(e, customMap);
                    collected.push_back(std::make_shared<const SFileEntry>(std::move(e)));
                }
            });
            if (cancelled && cancelled())
                return;
            onDone(std::move(collected));
        });
    }

    void CPaneDataLoader::startLoad(const SPaneLocation& loc, TCancelPredicate cancelled, TLoadCallback onDone) {
        if (loc.kind == ELocationKind::Archive) {
            CArchiveService::startList(loc.path, {}, cancelled, [loc, cancelled, onDone = std::move(onDone)](TResult<std::vector<SArchiveListEntry>> listed) mutable {
                if (cancelled && cancelled())
                    return;
                runInteractive([loc, listed = std::move(listed), onDone = std::move(onDone)]() mutable {
                    SPaneLoadResult result;
                    if (listed.has_value()) {
                        const auto implied  = withImpliedArchiveDirs(*listed);
                        auto       children = archiveChildren(loc.path, loc.inner, implied);
                        result.entries.reserve(children.size());
                        for (auto& e : children)
                            result.entries.push_back(std::make_shared<const SFileEntry>(std::move(e)));
                    } else {
                        result.errorText = listed.error().toQString();
                    }
                    onDone(std::move(result));
                });
            });
            return;
        }

        if (loc.kind == ELocationKind::Mtp) {
            const auto parsed = SMtpLocation::parse(loc.path.string());
            if (!parsed) {
                runInteractive([onDone = std::move(onDone)]() mutable { onDone(SPaneLoadResult{{}, QStringLiteral("Invalid MTP path")}); });
                return;
            }
            CMtpService::startListLocation(*parsed, [cancelled, onDone = std::move(onDone)](TResult<std::vector<SFileEntry>> listed) mutable {
                if (cancelled && cancelled())
                    return;
                runInteractive([listed = std::move(listed), onDone = std::move(onDone)]() mutable {
                    SPaneLoadResult result;
                    if (listed.has_value()) {
                        result.entries.reserve(listed->size());
                        for (auto& e : *listed)
                            result.entries.push_back(std::make_shared<const SFileEntry>(std::move(e)));
                    } else {
                        result.errorText = listed.error().toQString();
                    }
                    onDone(std::move(result));
                });
            });
            return;
        }

        if (loc.kind == ELocationKind::Adb) {
            const auto parsed = SAdbLocation::parse(loc.path.string());
            if (!parsed) {
                runInteractive([onDone = std::move(onDone)]() mutable { onDone(SPaneLoadResult{{}, QStringLiteral("Invalid ADB path")}); });
                return;
            }
            CAdbService::startListLocation(*parsed, [cancelled, onDone = std::move(onDone)](TResult<std::vector<SFileEntry>> listed) mutable {
                if (cancelled && cancelled())
                    return;
                runInteractive([listed = std::move(listed), onDone = std::move(onDone)]() mutable {
                    SPaneLoadResult result;
                    if (listed.has_value()) {
                        result.entries.reserve(listed->size());
                        for (auto& e : *listed)
                            result.entries.push_back(std::make_shared<const SFileEntry>(std::move(e)));
                    } else {
                        result.errorText = listed.error().toQString();
                    }
                    onDone(std::move(result));
                });
            });
            return;
        }

        runInteractive([loc, cancelled = std::move(cancelled), onDone = std::move(onDone)]() mutable {
            const auto      customMap = CCustomIconStore::snapshot();
            SPaneLoadResult result;

            if (loc.kind == ELocationKind::Dir) {
                auto res = CDirectoryScanner::scanShared(loc.path, cancelled, [&](SFileEntry& e) { applyCustomIcon(e, customMap); });
                if (res.has_value())
                    result.entries = std::move(*res);
                else
                    result.errorText = res.error().toQString();
            } else if (loc.kind == ELocationKind::Trash) {
                const auto items = CTrashService::list();
                result.entries.reserve(items.size());
                for (const auto& item : items) {
                    if (auto entry = entryFromPath(item.trashed, item.original.string()); entry.has_value()) {
                        entry->displayName = item.original.filename().string();
                        applyCustomIcon(*entry, customMap);
                        result.entries.push_back(std::make_shared<const SFileEntry>(std::move(*entry)));
                    }
                }
            } else if (loc.kind == ELocationKind::Recent) {
                const auto items = CXdgCollectionsStore::recentFiles(200);
                result.entries.reserve(items.size());
                for (const auto& p : items) {
                    if (auto entry = entryFromPath(p, p.parent_path().string()); entry.has_value()) {
                        applyCustomIcon(*entry, customMap);
                        result.entries.push_back(std::make_shared<const SFileEntry>(std::move(*entry)));
                    }
                }
            } else if (loc.kind == ELocationKind::Starred) {
                const auto items = CXdgCollectionsStore::starred();
                result.entries.reserve(items.size());
                for (const auto& p : items) {
                    if (auto entry = entryFromPath(p, p.parent_path().string()); entry.has_value()) {
                        applyCustomIcon(*entry, customMap);
                        result.entries.push_back(std::make_shared<const SFileEntry>(std::move(*entry)));
                    }
                }
            }

            onDone(std::move(result));
        });
    }

} // namespace loaf
