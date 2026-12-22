#include "EntrySerializer.hpp"

#include "../core/Util.hpp"

#include "qjsonarray.h"
#include "qjsondocument.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <string_view>

namespace loaf {

    namespace {

        constexpr char kHexDigits[16] = {'0', '1', '2', '3', '4', '5', '6', '7', '8', '9', 'a', 'b', 'c', 'd', 'e', 'f'};

        void           writeHexToQChar(QChar* dst, std::string_view src) noexcept {
            for (std::size_t i = 0; i < src.size(); ++i) {
                const auto b   = static_cast<unsigned char>(src[i]);
                dst[i * 2]     = QChar(kHexDigits[b >> 4U]);
                dst[i * 2 + 1] = QChar(kHexDigits[b & 0x0FU]);
            }
        }

        [[nodiscard]] QString buildThumbId(std::string_view path, std::int64_t suffixNum) {
            std::array<char, 32> numBuf{};
            const auto [ptr, ec]     = std::to_chars(numBuf.data(), numBuf.data() + numBuf.size(), suffixNum);
            const std::size_t numLen = (ec == std::errc{}) ? static_cast<std::size_t>(ptr - numBuf.data()) : 0;

            QString           out;
            out.resize(static_cast<qsizetype>(path.size() * 2 + 1 + numLen));
            QChar* dst = out.data();
            writeHexToQChar(dst, path);
            dst[path.size() * 2] = QChar(u'-');
            for (std::size_t i = 0; i < numLen; ++i)
                dst[path.size() * 2 + 1 + i] = QChar(numBuf[i]);
            return out;
        }

    } // namespace

    SParsedCustomIcon CEntrySerializer::parseCustomIcon(std::string_view spec) {
        SParsedCustomIcon out;
        if (spec.empty())
            return out;
        const QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromRawData(spec.data(), static_cast<qsizetype>(spec.size())));
        if (!doc.isObject())
            return out;
        const QJsonObject obj = doc.object();
        out.kind              = obj.value(QStringLiteral("kind")).toString();
        out.name              = obj.value(QStringLiteral("name")).toString();
        out.weight            = obj.value(QStringLiteral("weight")).toString();
        out.color             = obj.value(QStringLiteral("color")).toString();
        return out;
    }

    QString CEntrySerializer::hexEncodePath(const std::string& path) {
        QString out;
        out.resize(static_cast<qsizetype>(path.size() * 2));
        writeHexToQChar(out.data(), path);
        return out;
    }

    QString CEntrySerializer::thumbIdFor(const SFileEntry& entry) {
        if (!entry.customIconImage.empty())
            return buildThumbId(entry.customIconImage, 0);
        return entry.thumbable ? buildThumbId(entry.path, entry.modified) : QString{};
    }

    QString CEntrySerializer::parentPathString(const std::string& path) {
        const std::string_view sv(path);
        std::size_t            slash = sv.rfind('/');
        if (slash == std::string_view::npos)
            return {};
        while (slash > 0 && sv[slash - 1] == '/')
            --slash;
        if (slash == 0)
            return QStringLiteral("/");
        return QString::fromUtf8(sv.data(), static_cast<qsizetype>(slash));
    }

    QJsonObject CEntrySerializer::entryToJson(int rowIndex, const SFileEntry& e, const SDateGroupContext& dateCtx, std::string_view groupBy, bool starred) {
        QJsonObject obj;
        obj.insert(QStringLiteral("index"), rowIndex);
        obj.insert(QStringLiteral("name"), QString::fromStdString(e.name));
        obj.insert(QStringLiteral("path"), QString::fromStdString(e.path));
        obj.insert(QStringLiteral("is_dir"), e.isDir);
        obj.insert(QStringLiteral("is_symlink"), e.isSymlink);
        obj.insert(QStringLiteral("is_hidden"), e.isHidden);
        obj.insert(QStringLiteral("size"), static_cast<qint64>(e.size));
        obj.insert(QStringLiteral("size_str"), e.isDir ? QString{} : QString::fromStdString(formatSize(e.size)));
        obj.insert(QStringLiteral("modified"), static_cast<qint64>(e.modified));
        obj.insert(QStringLiteral("icon"), QString::fromLatin1(e.icon));
        obj.insert(QStringLiteral("system_icon"), QString::fromLatin1(e.systemIcon));
        obj.insert(QStringLiteral("category"), QString::fromLatin1(e.category));
        obj.insert(QStringLiteral("thumbable"), e.thumbable || !e.customIconImage.empty());
        obj.insert(QStringLiteral("thumb_id"), thumbIdFor(e));
        obj.insert(QStringLiteral("detail"), QString::fromStdString(e.detail));
        obj.insert(QStringLiteral("display_name"), QString::fromStdString(e.displayName));
        obj.insert(QStringLiteral("starred"), starred);
        obj.insert(QStringLiteral("parent_path"), parentPathString(e.path));
        obj.insert(QStringLiteral("date_group"), QString::fromStdString(CFileSorter::dateGroupLabel(e.modified, dateCtx)));
        obj.insert(QStringLiteral("group_label"), QString::fromStdString(CFileSorter::groupLabel(e, groupBy, dateCtx)));
        obj.insert(QStringLiteral("custom_icon"), e.customIconSpec.empty() ? QString{} : QString::fromStdString(e.customIconSpec));
        return obj;
    }

    QVariantMap CEntrySerializer::entryToVariant(int rowIndex, const SFileEntry& e, const SDateGroupContext& dateCtx, std::string_view groupBy, bool starred) {
        QVariantMap map;
        map.insert(QStringLiteral("index"), rowIndex);
        map.insert(QStringLiteral("name"), QString::fromStdString(e.name));
        map.insert(QStringLiteral("path"), QString::fromStdString(e.path));
        map.insert(QStringLiteral("is_dir"), e.isDir);
        map.insert(QStringLiteral("is_symlink"), e.isSymlink);
        map.insert(QStringLiteral("is_hidden"), e.isHidden);
        map.insert(QStringLiteral("size"), static_cast<qulonglong>(e.size));
        map.insert(QStringLiteral("size_str"), e.isDir ? QString{} : QString::fromStdString(formatSize(e.size)));
        map.insert(QStringLiteral("modified"), static_cast<qlonglong>(e.modified));
        map.insert(QStringLiteral("icon"), QString::fromLatin1(e.icon));
        map.insert(QStringLiteral("system_icon"), QString::fromLatin1(e.systemIcon));
        map.insert(QStringLiteral("category"), QString::fromLatin1(e.category));
        map.insert(QStringLiteral("thumbable"), e.thumbable || !e.customIconImage.empty());
        map.insert(QStringLiteral("thumb_id"), thumbIdFor(e));
        map.insert(QStringLiteral("detail"), QString::fromStdString(e.detail));
        map.insert(QStringLiteral("display_name"), QString::fromStdString(e.displayName));
        map.insert(QStringLiteral("starred"), starred);
        map.insert(QStringLiteral("parent_path"), parentPathString(e.path));
        map.insert(QStringLiteral("date_group"), QString::fromStdString(CFileSorter::dateGroupLabel(e.modified, dateCtx)));
        map.insert(QStringLiteral("group_label"), QString::fromStdString(CFileSorter::groupLabel(e, groupBy, dateCtx)));
        map.insert(QStringLiteral("custom_icon"), e.customIconSpec.empty() ? QString{} : QString::fromStdString(e.customIconSpec));
        const SParsedCustomIcon parsedIcon = parseCustomIcon(e.customIconSpec);
        map.insert(QStringLiteral("custom_icon_kind"), parsedIcon.kind);
        map.insert(QStringLiteral("custom_icon_name"), parsedIcon.name);
        map.insert(QStringLiteral("custom_icon_weight"), parsedIcon.weight);
        map.insert(QStringLiteral("custom_icon_color"), parsedIcon.color);
        return map;
    }

    QString CEntrySerializer::itemsJsonSlice(const std::vector<EntryPtr>& rows, int start, int count, const SDateGroupContext& dateCtx, std::string_view groupBy,
                                             const TStarredSet& starredPaths) {
        if (start < 0 || count <= 0 || static_cast<std::size_t>(start) >= rows.size())
            return QStringLiteral("[]");
        QJsonArray        arr;
        const std::size_t begin = static_cast<std::size_t>(start);
        const std::size_t end   = std::min(rows.size(), begin + static_cast<std::size_t>(count));
        for (std::size_t i = begin; i < end; ++i) {
            const SFileEntry& e = *rows[i];
            arr.append(entryToJson(static_cast<int>(i), e, dateCtx, groupBy, starredPaths.contains(e.path)));
        }
        return QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact));
    }

    QVariantList CEntrySerializer::itemsVariantSlice(const std::vector<EntryPtr>& rows, int start, int count, const SDateGroupContext& dateCtx, std::string_view groupBy,
                                                     const TStarredSet& starredPaths) {
        QVariantList list;
        if (start < 0 || count <= 0 || static_cast<std::size_t>(start) >= rows.size())
            return list;
        const std::size_t begin = static_cast<std::size_t>(start);
        const std::size_t end   = std::min(rows.size(), begin + static_cast<std::size_t>(count));
        list.reserve(static_cast<qsizetype>(end - begin));
        for (std::size_t i = begin; i < end; ++i) {
            const SFileEntry& e = *rows[i];
            list.append(entryToVariant(static_cast<int>(i), e, dateCtx, groupBy, starredPaths.contains(e.path)));
        }
        return list;
    }

    QString CEntrySerializer::groupsJson(const std::vector<EntryPtr>& visibleRows, const SSortSpec& sortSpec, const SDateGroupContext& dateCtx) {
        if (sortSpec.groupBy == "none" || visibleRows.empty())
            return QStringLiteral("[]");
        QJsonArray  arr;
        std::string curTitle;
        std::size_t curStart = 0;
        for (std::size_t i = 0; i < visibleRows.size(); ++i) {
            const std::string title = CFileSorter::groupLabel(*visibleRows[i], sortSpec.groupBy, dateCtx);
            if (i == 0) {
                curTitle = title;
                curStart = 0;
            } else if (title != curTitle) {
                QJsonObject g;
                g.insert(QStringLiteral("title"), QString::fromStdString(curTitle));
                g.insert(QStringLiteral("start"), static_cast<int>(curStart));
                g.insert(QStringLiteral("count"), static_cast<int>(i - curStart));
                arr.append(g);
                curTitle = title;
                curStart = i;
            }
        }
        QJsonObject g;
        g.insert(QStringLiteral("title"), QString::fromStdString(curTitle));
        g.insert(QStringLiteral("start"), static_cast<int>(curStart));
        g.insert(QStringLiteral("count"), static_cast<int>(visibleRows.size() - curStart));
        arr.append(g);
        return QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact));
    }

} // namespace loaf
