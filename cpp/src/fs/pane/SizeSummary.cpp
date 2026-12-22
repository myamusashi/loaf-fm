#include "SizeSummary.hpp"

#include "../../core/Util.hpp"
#include "../../utils/FormatUtil.hpp"

#include <string>
#include <string_view>
#include <sys/stat.h>
#include <unordered_map>

namespace loaf {

    CPaneSizeSummary::CPaneSizeSummary() : mGeneration(std::make_shared<std::atomic<std::uint64_t>>(0)) {}

    void CPaneSizeSummary::cancel() {
        mGeneration->fetch_add(1, std::memory_order_seq_cst);
    }

    SSizeSummaryResult CPaneSizeSummary::directorySummary(const std::vector<EntryPtr>& visibleRows) {
        // Compute immediate regular-file byte total directly from scanned rows (0 extra syscalls).
        std::uint64_t totalBytes = 0;
        bool          hasRegular = false;
        for (const auto& entry : visibleRows) {
            if (!entry->isDir && !entry->isSymlink) {
                totalBytes += entry->size;
                hasRegular = true;
            }
        }
        return {hasRegular ? QString::fromStdString(formatSize(totalBytes)) : QString{}, QStringLiteral("ready")};
    }

    SSizeSummaryResult CPaneSizeSummary::selectionSummary(const CPaneSelection& selection, const std::vector<EntryPtr>& visibleRows) {
        if (selection.empty())
            return {};
        // Shallow in-memory regular-file sum: never recursively walk selected folders on click.
        const SShallowSizeSummary summary = selection.computeShallowSize(visibleRows);
        const QString             text    = (!summary.hasDirectory && summary.hasRegular) ? QString::fromStdString(formatSize(summary.totalBytes)) : QString{};
        return {text, QStringLiteral("ready")};
    }

    void CPaneSizeSummary::computeForPaths(const QStringList& paths, const std::vector<EntryPtr>& visibleRows, const CGuiDispatcher& dispatcher,
                                           std::function<void(SSizeSummaryResult)> onResult) {
        const std::uint64_t gen = mGeneration->fetch_add(1, std::memory_order_seq_cst) + 1;
        if (paths.isEmpty()) {
            onResult({});
            return;
        }

        std::vector<std::string> requested;
        requested.reserve(static_cast<std::size_t>(paths.size()));
        for (const QString& qPath : paths)
            requested.push_back(qPath.toStdString());

        std::unordered_map<std::string_view, const SFileEntry*> visibleByPath;
        if (!visibleRows.empty()) {
            visibleByPath.reserve(visibleRows.size());
            for (const auto& entry : visibleRows)
                visibleByPath.emplace(entry->path, entry.get());
        }

        std::uint64_t            totalBytes   = 0;
        bool                     hasDirectory = false;
        bool                     hasRegular   = false;
        std::vector<std::string> missingPaths;

        for (const std::string& p : requested) {
            if (const auto it = visibleByPath.find(p); it != visibleByPath.end()) {
                const SFileEntry& entry = *it->second;
                if (entry.isDir) {
                    hasDirectory = true;
                } else if (!entry.isSymlink) {
                    totalBytes += entry.size;
                    hasRegular = true;
                }
            } else {
                missingPaths.push_back(p);
            }
        }

        if (missingPaths.empty()) {
            const QString text = (!hasDirectory && hasRegular) ? QString::fromStdString(formatSize(totalBytes)) : QString{};
            onResult({text, QStringLiteral("ready")});
            return;
        }

        auto       genPtr = mGeneration;
        const auto token  = dispatcher.token();
        runInteractive([token, gen, genPtr, missingPaths = std::move(missingPaths), totalBytes, hasDirectory, hasRegular, onResult = std::move(onResult)]() mutable {
            for (const std::string& path : missingPaths) {
                if (genPtr->load(std::memory_order_seq_cst) != gen)
                    return;
                struct stat st{};
                if (::lstat(path.c_str(), &st) != 0)
                    continue;
                if (S_ISDIR(st.st_mode)) {
                    hasDirectory = true;
                } else if (S_ISREG(st.st_mode)) {
                    totalBytes += static_cast<std::uint64_t>(st.st_size);
                    hasRegular = true;
                }
            }
            CGuiDispatcher::post(token, [gen, genPtr, totalBytes, hasDirectory, hasRegular, onResult = std::move(onResult)]() {
                if (genPtr->load(std::memory_order_seq_cst) != gen)
                    return;
                QString text;
                if (!hasDirectory && hasRegular)
                    text = QString::fromStdString(formatSize(totalBytes));
                onResult({text, QStringLiteral("ready")});
            });
        });
    }

} // namespace loaf
