#include "Sorter.hpp"

#include "qstring.h"

#include <algorithm>
#include <cstring>
#include <vector>

namespace loaf {

    namespace {

        enum class ESortGroupBy : std::uint8_t {
            None,
            Name,
            Modified,
            Size,
            Type,
        };

        enum class ESortKey : std::uint8_t {
            Name,
            Modified,
            Size,
            Type,
        };

        enum class EFoldersOrder : std::uint8_t {
            First,
            Last,
            Mixed,
        };

        struct SParsedSortSpec {
            ESortGroupBy  groupBy        = ESortGroupBy::None;
            bool          groupAscending = true;
            ESortKey      key            = ESortKey::Name;
            bool          ascending      = true;
            EFoldersOrder folders        = EFoldersOrder::First;
        };

        [[nodiscard]] SParsedSortSpec parseSortSpec(const SSortSpec& spec) noexcept {
            SParsedSortSpec out;
            out.groupAscending = spec.groupAscending;
            out.ascending      = spec.ascending;

            if (spec.groupBy == "name")
                out.groupBy = ESortGroupBy::Name;
            else if (spec.groupBy == "modified")
                out.groupBy = ESortGroupBy::Modified;
            else if (spec.groupBy == "size")
                out.groupBy = ESortGroupBy::Size;
            else if (spec.groupBy == "type")
                out.groupBy = ESortGroupBy::Type;

            if (spec.key == "modified")
                out.key = ESortKey::Modified;
            else if (spec.key == "size")
                out.key = ESortKey::Size;
            else if (spec.key == "type")
                out.key = ESortKey::Type;
            else
                out.key = ESortKey::Name;

            if (spec.folders == "last")
                out.folders = EFoldersOrder::Last;
            else if (spec.folders == "mixed")
                out.folders = EFoldersOrder::Mixed;
            else
                out.folders = EFoldersOrder::First;

            return out;
        }

        [[nodiscard]] constexpr bool isAsciiDigit(unsigned char c) noexcept {
            return c >= '0' && c <= '9';
        }

        [[nodiscard]] constexpr unsigned char toAsciiLower(unsigned char c) noexcept {
            return (c >= 'A' && c <= 'Z') ? static_cast<unsigned char>(c + ('a' - 'A')) : c;
        }

        [[nodiscard]] constexpr std::string_view extensionSlice(std::string_view name) noexcept {
            const std::size_t dot = name.rfind('.');
            if (dot == std::string_view::npos || dot == 0 || dot + 1 >= name.size())
                return {};
            return name.substr(dot + 1);
        }

        [[nodiscard]] std::strong_ordering compareExtensionSlices(std::string_view a, std::string_view b) noexcept {
            const std::size_t n = std::min(a.size(), b.size());
            for (std::size_t i = 0; i < n; ++i) {
                const unsigned char ca = toAsciiLower(static_cast<unsigned char>(a[i]));
                const unsigned char cb = toAsciiLower(static_cast<unsigned char>(b[i]));
                if (ca != cb)
                    return ca <=> cb;
            }
            return a.size() <=> b.size();
        }

        [[nodiscard]] constexpr std::strong_ordering reverseOrder(std::strong_ordering ord) noexcept {
            return 0 <=> ord;
        }

        [[nodiscard]] constexpr std::uint8_t sizeBucketRank(const SFileEntry& entry) noexcept {
            if (entry.isDir)
                return 0;
            if (entry.size == 0)
                return 1;
            if (entry.size < 1024ULL * 1024ULL)
                return 2;
            if (entry.size < 100ULL * 1024ULL * 1024ULL)
                return 3;
            if (entry.size < 1024ULL * 1024ULL * 1024ULL)
                return 4;
            return 5;
        }

        [[nodiscard]] constexpr std::string_view typeGroupLabelView(std::string_view category, bool isDir) noexcept {
            if (isDir || category == "folder")
                return "Folders";
            if (category == "document")
                return "Documents";
            if (category == "image")
                return "Images";
            if (category == "video")
                return "Videos";
            if (category == "audio")
                return "Audio";
            if (category == "code")
                return "Code & Scripts";
            if (category == "archive")
                return "Archives";
            if (category == "text")
                return "Plain Text";
            if (category == "font")
                return "Fonts";
            if (category == "application")
                return "Applications";
            return "Other Files";
        }

        struct SNameGroupKey {
            std::uint8_t                   rank = 2;
            std::uint8_t                   len  = 0;
            std::array<char, 16>           buf  = {};

            [[nodiscard]] std::string_view view() const noexcept {
                return std::string_view(buf.data(), len);
            }
        };

        [[nodiscard]] SNameGroupKey computeNameGroupKey(std::string_view name) {
            while (!name.empty() && name.front() == '.')
                name.remove_prefix(1);
            if (name.empty())
                return {2, 0, {}};
            const unsigned char firstByte = static_cast<unsigned char>(name.front());
            if (firstByte < 0x80U) {
                if (firstByte >= '0' && firstByte <= '9')
                    return {1, 0, {}};
                if (firstByte >= 'A' && firstByte <= 'Z') {
                    SNameGroupKey k{0, 1, {}};
                    k.buf[0] = static_cast<char>(firstByte);
                    return k;
                }
                if (firstByte >= 'a' && firstByte <= 'z') {
                    SNameGroupKey k{0, 1, {}};
                    k.buf[0] = static_cast<char>(firstByte - ('a' - 'A'));
                    return k;
                }
                return {2, 0, {}};
            }

            // First UTF-8 codepoint is at most 4 bytes.
            const std::size_t sliceLen = std::min<std::size_t>(name.size(), 4);
            const QString     q        = QString::fromUtf8(name.data(), static_cast<qsizetype>(sliceLen));
            if (q.isEmpty())
                return {2, 0, {}};
            const QChar first = q.at(0);
            if (first.isLetter()) {
                const QByteArray utf8 = QString(first).toUpper().toUtf8();
                SNameGroupKey    k{0, static_cast<std::uint8_t>(std::min<qsizetype>(utf8.size(), 16)), {}};
                std::memcpy(k.buf.data(), utf8.constData(), k.len);
                return k;
            }
            return {2, 0, {}};
        }

        [[nodiscard]] std::strong_ordering compareNameGroupKeys(const SNameGroupKey& a, const SNameGroupKey& b, bool ascending) {
            auto ord = a.rank <=> b.rank;
            if (ord == 0 && a.rank == 0) {
                if (a.len == 1 && b.len == 1)
                    ord = static_cast<unsigned char>(a.buf[0]) <=> static_cast<unsigned char>(b.buf[0]);
                else
                    ord = CFileSorter::naturalCmp(a.view(), b.view());
            }
            return ascending ? ord : reverseOrder(ord);
        }

        [[nodiscard]] std::strong_ordering compareSizeGroup(const SFileEntry& a, std::uint8_t rankA, const SFileEntry& b, std::uint8_t rankB, EFoldersOrder folders,
                                                            bool groupAscending) noexcept {
            if (a.isDir && b.isDir)
                return std::strong_ordering::equal;
            if (a.isDir != b.isDir) {
                if (folders == EFoldersOrder::Last)
                    return a.isDir ? std::strong_ordering::greater : std::strong_ordering::less;
                if (folders == EFoldersOrder::Mixed) {
                    const auto ord = a.isDir ? std::strong_ordering::less : std::strong_ordering::greater;
                    return groupAscending ? ord : reverseOrder(ord);
                }
                return a.isDir ? std::strong_ordering::less : std::strong_ordering::greater;
            }
            const auto ord = rankA <=> rankB;
            return groupAscending ? ord : reverseOrder(ord);
        }

        struct SSortRow {
            std::size_t       index           = 0;
            const SFileEntry* entry           = nullptr;
            SDateBucketKey    dateBucket      = {};
            bool              modifiedUnknown = false;
            std::uint8_t      sizeRank        = 0;
            SNameGroupKey     nameGroup       = {};
            std::string_view  typeGroup;
            std::string_view  extSlice;
        };

        [[nodiscard]] SSortRow makeSortRow(std::size_t idx, const SFileEntry& entry, const SParsedSortSpec& spec, const SDateGroupContext& ctx) {
            SSortRow row;
            row.index = idx;
            row.entry = &entry;
            if (spec.groupBy == ESortGroupBy::Modified) {
                row.dateBucket      = CFileSorter::dateBucketKey(entry.modified, ctx);
                row.modifiedUnknown = row.dateBucket.isUnknown;
            } else if (spec.key == ESortKey::Modified) {
                row.modifiedUnknown = !hasValidLocaltime(entry.modified);
            }
            if (spec.groupBy == ESortGroupBy::Name)
                row.nameGroup = computeNameGroupKey(entry.name);
            else if (spec.groupBy == ESortGroupBy::Size)
                row.sizeRank = sizeBucketRank(entry);
            else if (spec.groupBy == ESortGroupBy::Type)
                row.typeGroup = typeGroupLabelView(entry.category, entry.isDir);
            if (spec.key == ESortKey::Type)
                row.extSlice = extensionSlice(entry.name);
            return row;
        }

        [[nodiscard]] std::strong_ordering compareSortRows(const SSortRow& ra, const SSortRow& rb, const SParsedSortSpec& spec) {
            const SFileEntry& a = *ra.entry;
            const SFileEntry& b = *rb.entry;

            if (spec.groupBy != ESortGroupBy::None) {
                std::strong_ordering g = std::strong_ordering::equal;
                switch (spec.groupBy) {
                    case ESortGroupBy::Name: g = compareNameGroupKeys(ra.nameGroup, rb.nameGroup, spec.groupAscending); break;
                    case ESortGroupBy::Modified: g = CFileSorter::compareDateGroupKeys(ra.dateBucket, rb.dateBucket, spec.groupAscending); break;
                    case ESortGroupBy::Size: g = compareSizeGroup(a, ra.sizeRank, b, rb.sizeRank, spec.folders, spec.groupAscending); break;
                    case ESortGroupBy::Type: {
                        const auto ord = CFileSorter::naturalCmp(ra.typeGroup, rb.typeGroup);
                        g              = spec.groupAscending ? ord : reverseOrder(ord);
                        break;
                    }
                    case ESortGroupBy::None: break;
                }
                if (g != 0)
                    return g;
            }

            if (spec.folders != EFoldersOrder::Mixed && a.isDir != b.isDir) {
                if (spec.folders == EFoldersOrder::Last)
                    return a.isDir ? std::strong_ordering::greater : std::strong_ordering::less;
                return a.isDir ? std::strong_ordering::less : std::strong_ordering::greater;
            }

            auto                 byName = [&]() { return CFileSorter::naturalCmp(a.name, b.name); };

            std::strong_ordering ord = std::strong_ordering::equal;
            switch (spec.key) {
                case ESortKey::Name:
                    ord = byName();
                    if (!spec.ascending)
                        ord = reverseOrder(ord);
                    break;
                case ESortKey::Modified:
                    if (ra.modifiedUnknown && rb.modifiedUnknown)
                        ord = std::strong_ordering::equal;
                    else if (ra.modifiedUnknown)
                        ord = std::strong_ordering::greater;
                    else if (rb.modifiedUnknown)
                        ord = std::strong_ordering::less;
                    else {
                        ord = b.modified <=> a.modified;
                        if (!spec.ascending)
                            ord = reverseOrder(ord);
                    }
                    break;
                case ESortKey::Size:
                    ord = a.size <=> b.size;
                    if (ord == 0)
                        ord = byName();
                    if (!spec.ascending)
                        ord = reverseOrder(ord);
                    break;
                case ESortKey::Type:
                    ord = std::string_view(a.category) <=> std::string_view(b.category);
                    if (ord == 0)
                        ord = compareExtensionSlices(ra.extSlice, rb.extSlice);
                    if (ord == 0)
                        ord = byName();
                    if (!spec.ascending)
                        ord = reverseOrder(ord);
                    break;
            }

            if (ord == 0)
                ord = byName();
            if (ord == 0)
                ord = a.path <=> b.path;
            return ord;
        }

        [[nodiscard]] constexpr bool canDirectSort(const SParsedSortSpec& spec) noexcept {
            return spec.groupBy == ESortGroupBy::None && (spec.key == ESortKey::Name || spec.key == ESortKey::Size);
        }

        [[nodiscard]] std::strong_ordering compareUngroupedDirect(const SFileEntry& a, const SFileEntry& b, const SParsedSortSpec& spec) {
            if (spec.folders != EFoldersOrder::Mixed && a.isDir != b.isDir) {
                if (spec.folders == EFoldersOrder::Last)
                    return a.isDir ? std::strong_ordering::greater : std::strong_ordering::less;
                return a.isDir ? std::strong_ordering::less : std::strong_ordering::greater;
            }

            std::strong_ordering ord = std::strong_ordering::equal;
            if (spec.key == ESortKey::Name) {
                ord = CFileSorter::naturalCmp(a.name, b.name);
                if (!spec.ascending)
                    ord = reverseOrder(ord);
            } else {
                ord = a.size <=> b.size;
                if (ord == 0)
                    ord = CFileSorter::naturalCmp(a.name, b.name);
                if (!spec.ascending)
                    ord = reverseOrder(ord);
            }

            if (ord == 0)
                ord = CFileSorter::naturalCmp(a.name, b.name);
            if (ord == 0)
                ord = a.path <=> b.path;
            return ord;
        }

        template <typename T>
        void applyPermutationInPlace(std::span<T> items, const std::vector<SSortRow>& rows) {
            const std::size_t n = items.size();
            std::vector<bool> done(n, false);
            for (std::size_t i = 0; i < n; ++i) {
                if (done[i] || rows[i].index == i) {
                    done[i] = true;
                    continue;
                }
                T           tmp = std::move(items[i]);
                std::size_t cur = i;
                while (rows[cur].index != i) {
                    const std::size_t next = rows[cur].index;
                    items[cur]             = std::move(items[next]);
                    done[cur]              = true;
                    cur                    = next;
                }
                items[cur] = std::move(tmp);
                done[cur]  = true;
            }
        }

    } // namespace

    std::strong_ordering CFileSorter::naturalCmp(std::string_view a, std::string_view b) {
        std::size_t ai = 0;
        std::size_t bi = 0;
        while (ai < a.size() && bi < b.size()) {
            const unsigned char ca = static_cast<unsigned char>(a[ai]);
            const unsigned char cb = static_cast<unsigned char>(b[bi]);
            if (isAsciiDigit(ca) && isAsciiDigit(cb)) {
                const std::size_t sa = ai;
                const std::size_t sb = bi;
                while (ai < a.size() && isAsciiDigit(static_cast<unsigned char>(a[ai])))
                    ++ai;
                while (bi < b.size() && isAsciiDigit(static_cast<unsigned char>(b[bi])))
                    ++bi;
                std::string_view ta = a.substr(sa, ai - sa);
                std::string_view tb = b.substr(sb, bi - sb);
                while (!ta.empty() && ta.front() == '0')
                    ta.remove_prefix(1);
                while (!tb.empty() && tb.front() == '0')
                    tb.remove_prefix(1);
                if (ta.size() != tb.size())
                    return ta.size() <=> tb.size();
                if (const auto ord = ta <=> tb; ord != 0)
                    return ord;
            } else {
                const unsigned char la = toAsciiLower(ca);
                const unsigned char lb = toAsciiLower(cb);
                if (la != lb)
                    return la <=> lb;
                ++ai;
                ++bi;
            }
        }
        if (ai == a.size() && bi == b.size())
            return a <=> b;
        return (ai == a.size()) ? std::strong_ordering::less : std::strong_ordering::greater;
    }

    std::string CFileSorter::nameGroupLabel(std::string_view name) {
        const SNameGroupKey k = computeNameGroupKey(name);
        if (k.rank == 1)
            return "0\xE2\x80\x93"
                   "9";
        if (k.rank == 2)
            return "Other";
        return std::string(k.view());
    }

    std::string CFileSorter::sizeGroupLabel(const SFileEntry& entry) {
        if (entry.isDir)
            return "Folders";
        if (entry.size == 0)
            return "Empty (0 B)";
        if (entry.size < 1024ULL * 1024ULL)
            return "Small (< 1 MiB)";
        if (entry.size < 100ULL * 1024ULL * 1024ULL)
            return "Medium (1 MiB \xE2\x80\x93 <100 MiB)";
        if (entry.size < 1024ULL * 1024ULL * 1024ULL)
            return "Large (100 MiB \xE2\x80\x93 <1 GiB)";
        return "Huge (\xE2\x89\xA5 1 GiB)";
    }

    std::string CFileSorter::typeGroupLabel(std::string_view category, bool isDir) {
        return std::string(typeGroupLabelView(category, isDir));
    }

    std::string CFileSorter::groupLabel(const SFileEntry& entry, std::string_view groupBy, const SDateGroupContext& ctx) {
        if (groupBy == "name")
            return nameGroupLabel(entry.name);
        if (groupBy == "modified")
            return dateGroupLabel(entry.modified, ctx);
        if (groupBy == "size")
            return sizeGroupLabel(entry);
        if (groupBy == "type")
            return typeGroupLabel(entry.category, entry.isDir);
        return {};
    }

    std::strong_ordering CFileSorter::compare(const SFileEntry& a, const SFileEntry& b, const SSortSpec& spec) {
        return compareWithCtx(a, b, spec, SDateGroupContext::create(0));
    }

    std::strong_ordering CFileSorter::compareWithCtx(const SFileEntry& a, const SFileEntry& b, const SSortSpec& spec, const SDateGroupContext& ctx) {
        const SParsedSortSpec parsed = parseSortSpec(spec);
        return compareSortRows(makeSortRow(0, a, parsed, ctx), makeSortRow(1, b, parsed, ctx), parsed);
    }

    void CFileSorter::sort(std::span<SFileEntry> entries, const SSortSpec& spec) {
        sortWithCtx(entries, spec, SDateGroupContext::create(0));
    }

    void CFileSorter::sortWithCtx(std::span<SFileEntry> entries, const SSortSpec& spec, const SDateGroupContext& ctx) {
        if (entries.size() <= 1)
            return;
        const SParsedSortSpec parsed = parseSortSpec(spec);
        if (canDirectSort(parsed)) {
            std::ranges::sort(entries, [&](const SFileEntry& a, const SFileEntry& b) { return compareUngroupedDirect(a, b, parsed) < 0; });
            return;
        }
        std::vector<SSortRow> rows;
        rows.reserve(entries.size());
        for (std::size_t i = 0; i < entries.size(); ++i)
            rows.push_back(makeSortRow(i, entries[i], parsed, ctx));
        std::ranges::sort(rows, [&](const SSortRow& a, const SSortRow& b) { return compareSortRows(a, b, parsed) < 0; });
        applyPermutationInPlace(entries, rows);
    }

    void CFileSorter::sortShared(std::span<EntryPtr> entries, const SSortSpec& spec, const SDateGroupContext& ctx) {
        if (entries.size() <= 1)
            return;
        const SParsedSortSpec parsed = parseSortSpec(spec);
        if (canDirectSort(parsed)) {
            std::ranges::sort(entries, [&](const EntryPtr& a, const EntryPtr& b) { return compareUngroupedDirect(*a, *b, parsed) < 0; });
            return;
        }
        std::vector<SSortRow> rows;
        rows.reserve(entries.size());
        for (std::size_t i = 0; i < entries.size(); ++i)
            rows.push_back(makeSortRow(i, *entries[i], parsed, ctx));
        std::ranges::sort(rows, [&](const SSortRow& a, const SSortRow& b) { return compareSortRows(a, b, parsed) < 0; });
        applyPermutationInPlace(entries, rows);
    }

} // namespace loaf
