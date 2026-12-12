#include "DiskUsageTree.hpp"

#include "../../core/Util.hpp"

#include "qstring.h"

#include <algorithm>
#include <format>
#include <limits>
#include <utility>

namespace loaf {

    namespace {

        [[nodiscard]] std::uint64_t saturatingAdd(std::uint64_t a, std::uint64_t b) noexcept {
            constexpr auto kMax = std::numeric_limits<std::uint64_t>::max();
            return (b > kMax - a) ? kMax : (a + b);
        }

        [[nodiscard]] QJsonObject makeEntryJson(std::int64_t nodeId, const std::string& name, const std::string& path, bool isDir, bool isSummary, std::uint64_t alloc,
                                                std::uint64_t logical, double sharePercent, std::uint64_t fileCount, std::uint64_t dirCount, bool hasError) {
            QJsonObject obj;
            obj.insert(QStringLiteral("node_id"), static_cast<qint64>(nodeId));
            obj.insert(QStringLiteral("name"), QString::fromStdString(name));
            obj.insert(QStringLiteral("path"), QString::fromStdString(path));
            obj.insert(QStringLiteral("is_dir"), isDir);
            obj.insert(QStringLiteral("is_summary"), isSummary);
            obj.insert(QStringLiteral("allocated_bytes"), static_cast<qint64>(alloc));
            obj.insert(QStringLiteral("allocated_str"), QString::fromStdString(formatSize(alloc)));
            obj.insert(QStringLiteral("logical_bytes"), static_cast<qint64>(logical));
            obj.insert(QStringLiteral("logical_str"), QString::fromStdString(formatSize(logical)));
            obj.insert(QStringLiteral("share_percent"), sharePercent);
            obj.insert(QStringLiteral("file_count"), static_cast<qint64>(fileCount));
            obj.insert(QStringLiteral("dir_count"), static_cast<qint64>(dirCount));
            obj.insert(QStringLiteral("has_error"), hasError);
            return obj;
        }

        [[nodiscard]] QJsonObject makeRingJson(std::int64_t nodeId, std::size_t parentId, std::size_t depth, const std::string& name, const std::string& path, bool isDir,
                                               std::uint64_t alloc, double sharePercent, double startFrac, double endFrac, int colorSlot) {
            QJsonObject obj;
            obj.insert(QStringLiteral("node_id"), static_cast<qint64>(nodeId));
            obj.insert(QStringLiteral("parent_id"), static_cast<qint64>(parentId));
            obj.insert(QStringLiteral("depth"), static_cast<qint64>(depth));
            obj.insert(QStringLiteral("name"), QString::fromStdString(name));
            obj.insert(QStringLiteral("path"), QString::fromStdString(path));
            obj.insert(QStringLiteral("is_dir"), isDir);
            obj.insert(QStringLiteral("allocated_bytes"), static_cast<qint64>(alloc));
            obj.insert(QStringLiteral("allocated_str"), QString::fromStdString(formatSize(alloc)));
            obj.insert(QStringLiteral("share_percent"), sharePercent);
            obj.insert(QStringLiteral("start_frac"), startFrac);
            obj.insert(QStringLiteral("end_frac"), endFrac);
            obj.insert(QStringLiteral("color_slot"), colorSlot);
            return obj;
        }

    } // namespace

    std::string SDiskScanTree::displayName(const std::filesystem::path& path) {
        const std::string name = path.filename().string();
        return name.empty() ? path.string() : name;
    }

    SDiskScanTree SDiskScanTree::failed(const std::filesystem::path& root, std::string message) {
        const std::string rootStr = root.string();
        SDiskScanTree     tree;
        tree.rootPath     = rootStr;
        tree.status       = "failed";
        tree.errorCount   = 1;
        tree.errorMessage = std::move(message);
        tree.nodes.push_back(SDiskNode{
            .id       = 0,
            .parent   = std::nullopt,
            .name     = displayName(root),
            .path     = rootStr,
            .isDir    = true,
            .hasError = true,
        });
        return tree;
    }

    QJsonObject SDiskScanTree::focusJson(std::uint64_t scanId, std::size_t requestedId) const {
        if (nodes.empty()) {
            QJsonObject invalid;
            invalid.insert(QStringLiteral("valid"), false);
            return invalid;
        }

        const std::size_t nodeId = (requestedId < nodes.size() && nodes[requestedId].isDir) ? requestedId : 0;
        const SDiskNode&  node   = nodes[nodeId];

        QJsonObject       obj;
        obj.insert(QStringLiteral("valid"), true);
        obj.insert(QStringLiteral("scan_id"), static_cast<qint64>(scanId));
        obj.insert(QStringLiteral("node_id"), static_cast<qint64>(node.id));
        obj.insert(QStringLiteral("root_path"), QString::fromStdString(rootPath));
        obj.insert(QStringLiteral("focus_path"), QString::fromStdString(node.path));
        obj.insert(QStringLiteral("focus_name"), QString::fromStdString(node.name));
        obj.insert(QStringLiteral("allocated_bytes"), static_cast<qint64>(node.allocatedBytes));
        obj.insert(QStringLiteral("allocated_str"), QString::fromStdString(formatSize(node.allocatedBytes)));
        obj.insert(QStringLiteral("logical_bytes"), static_cast<qint64>(node.logicalBytes));
        obj.insert(QStringLiteral("logical_str"), QString::fromStdString(formatSize(node.logicalBytes)));
        obj.insert(QStringLiteral("file_count"), static_cast<qint64>(node.fileCount));
        obj.insert(QStringLiteral("dir_count"), static_cast<qint64>(node.dirCount));
        obj.insert(QStringLiteral("status"), QString::fromStdString(status));
        obj.insert(QStringLiteral("error_count"), static_cast<qint64>(errorCount));
        obj.insert(QStringLiteral("error_message"), QString::fromStdString(errorMessage));
        obj.insert(QStringLiteral("mount_point"), QString::fromStdString(mountPoint));
        obj.insert(QStringLiteral("fs_type"), QString::fromStdString(fsType));
        obj.insert(QStringLiteral("fs_total_bytes"), static_cast<qint64>(fsTotalBytes));
        obj.insert(QStringLiteral("fs_free_bytes"), static_cast<qint64>(fsFreeBytes));
        obj.insert(QStringLiteral("fs_total_str"), fsTotalBytes > 0 ? QString::fromStdString(formatSize(fsTotalBytes)) : QString{});
        obj.insert(QStringLiteral("fs_free_str"), fsTotalBytes > 0 ? QString::fromStdString(formatSize(fsFreeBytes)) : QString{});
        obj.insert(QStringLiteral("breadcrumbs"), buildBreadcrumbs(nodeId));
        obj.insert(QStringLiteral("entries"), buildEntries(node, node.allocatedBytes));
        obj.insert(QStringLiteral("rings"), buildRings(node));
        return obj;
    }

    QJsonArray SDiskScanTree::buildBreadcrumbs(std::size_t nodeId) const {
        std::vector<std::size_t>   chain;
        std::optional<std::size_t> cursor = nodeId;
        while (cursor.has_value() && *cursor < nodes.size()) {
            chain.push_back(*cursor);
            cursor = nodes[*cursor].parent;
        }
        std::ranges::reverse(chain);

        QJsonArray crumbs;
        for (const std::size_t id : chain) {
            const SDiskNode& cur = nodes[id];
            QJsonObject      item;
            item.insert(QStringLiteral("node_id"), static_cast<qint64>(cur.id));
            item.insert(QStringLiteral("name"), QString::fromStdString(cur.name));
            item.insert(QStringLiteral("path"), QString::fromStdString(cur.path));
            crumbs.append(item);
        }
        return crumbs;
    }

    QJsonArray SDiskScanTree::buildEntries(const SDiskNode& focus, std::uint64_t totalAlloc) const {
        QJsonArray    entries;
        std::uint64_t omittedFiles   = 0;
        std::uint64_t omittedAlloc   = 0;
        std::uint64_t omittedLogical = 0;

        for (const std::size_t childId : focus.children) {
            const SDiskNode& child = nodes[childId];
            // Keep all folders accessible in the list even when file count is huge.
            if (!child.isDir && static_cast<std::size_t>(entries.size()) >= kDiskUsageMaxListEntries) {
                ++omittedFiles;
                omittedAlloc   = saturatingAdd(omittedAlloc, child.allocatedBytes);
                omittedLogical = saturatingAdd(omittedLogical, child.logicalBytes);
                continue;
            }
            const double pct = totalAlloc > 0 ? (static_cast<double>(child.allocatedBytes) / static_cast<double>(totalAlloc)) * 100.0 : 0.0;
            entries.append(makeEntryJson(static_cast<std::int64_t>(child.id), child.name, child.path, child.isDir, false, child.allocatedBytes, child.logicalBytes, pct,
                                         child.fileCount, child.dirCount, child.hasError));
        }

        if (omittedFiles > 0) {
            const double pct = totalAlloc > 0 ? (static_cast<double>(omittedAlloc) / static_cast<double>(totalAlloc)) * 100.0 : 0.0;
            entries.append(makeEntryJson(-1, std::format("{} more small files", omittedFiles), {}, false, true, omittedAlloc, omittedLogical, pct, omittedFiles, 0, false));
        }
        return entries;
    }

    QJsonArray SDiskScanTree::buildRings(const SDiskNode& focus) const {
        QJsonArray segments;
        if (focus.allocatedBytes == 0)
            return segments;
        pushRingChildren(focus.id, focus.allocatedBytes, 0, 0.0, 1.0, std::nullopt, segments);
        return segments;
    }

    void SDiskScanTree::pushRingChildren(std::size_t parentId, std::uint64_t rootTotal, std::size_t depth, double spanStart, double spanEnd, std::optional<int> inheritedSlot,
                                         QJsonArray& out) const {
        if (depth >= kDiskUsageMaxRingDepth || static_cast<std::size_t>(out.size()) >= kDiskUsageMaxRingSegments)
            return;
        const SDiskNode& parent = nodes[parentId];
        if (parent.allocatedBytes == 0 || spanEnd <= spanStart)
            return;

        const double  span          = spanEnd - spanStart;
        double        cursor        = spanStart;
        std::uint64_t otherBytes    = 0;
        std::size_t   emittedInRing = 0;

        for (std::size_t idx = 0; idx < parent.children.size(); ++idx) {
            const SDiskNode& child = nodes[parent.children[idx]];
            if (child.allocatedBytes == 0)
                continue;
            const double frac = span * (static_cast<double>(child.allocatedBytes) / static_cast<double>(parent.allocatedBytes));
            if (static_cast<std::size_t>(out.size()) >= kDiskUsageMaxRingSegments || emittedInRing >= kDiskUsageMaxChildrenPerRing || frac < kDiskUsageMinArcFraction) {
                otherBytes = saturatingAdd(otherBytes, child.allocatedBytes);
                continue;
            }

            const double segEnd       = std::min(cursor + frac, spanEnd);
            const int    slot         = inheritedSlot.value_or(static_cast<int>(idx));
            const double sharePercent = (static_cast<double>(child.allocatedBytes) / static_cast<double>(rootTotal)) * 100.0;
            out.append(
                makeRingJson(static_cast<std::int64_t>(child.id), parentId, depth, child.name, child.path, child.isDir, child.allocatedBytes, sharePercent, cursor, segEnd, slot));
            ++emittedInRing;

            if (child.isDir && depth + 1 < kDiskUsageMaxRingDepth)
                pushRingChildren(child.id, rootTotal, depth + 1, cursor, segEnd, slot, out);
            cursor = segEnd;
        }

        if (otherBytes > 0 && static_cast<std::size_t>(out.size()) < kDiskUsageMaxRingSegments) {
            const double frac = spanEnd - cursor;
            if (frac >= kDiskUsageMinArcFraction) {
                const double sharePercent = (static_cast<double>(otherBytes) / static_cast<double>(rootTotal)) * 100.0;
                out.append(makeRingJson(-1, parentId, depth, "Other", {}, false, otherBytes, sharePercent, cursor, spanEnd, -1));
            }
        }
    }

} // namespace loaf
