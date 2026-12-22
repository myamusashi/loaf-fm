#include "FileInspectionController.hpp"

#include "../desktop/FileInfoProvider.hpp"
#include "../desktop/MetadataExtractor.hpp"
#include "../desktop/QuickLookProvider.hpp"
#include "../fs/SizeTotals.hpp"
#include "CoreHelpers.hpp"
#include "Util.hpp"

#include "qjsonarray.h"
#include "qjsondocument.h"
#include "qjsonobject.h"

#include <filesystem>
#include <string>
#include <vector>

namespace loaf {

    CFileInspectionController::CFileInspectionController(QObject* parent) : QObject(parent), mDispatcher(this) {}

    CFileInspectionController::~CFileInspectionController() {
        mDispatcher.invalidate();
    }

    QVariantMap CFileInspectionController::probePath(const QString& path) const {
        const SPathProbe probed = CFileInfoProvider::probePath(std::filesystem::path(path.toStdString()));
        return {
            {QStringLiteral("exists"), probed.exists},
            {QStringLiteral("is_dir"), probed.isDir},
            {QStringLiteral("parent"), QString::fromStdString(probed.parent)},
        };
    }

    QString CFileInspectionController::itemInfo(const QString& path) const {
        return QString::fromUtf8(QJsonDocument(CFileInfoProvider::itemInfo(std::filesystem::path(path.toStdString()))).toJson(QJsonDocument::Compact));
    }

    QString CFileInspectionController::guessQuickLookKind(const QString& path) const {
        const std::string_view kind = CQuickLookProvider::guessKind(path.toStdString());
        return QString::fromLatin1(kind.data(), static_cast<qsizetype>(kind.size()));
    }

    QString CFileInspectionController::quickLook(const QString& path) const {
        const SQuickLook ql = CQuickLookProvider::quickLook(std::filesystem::path(path.toStdString()));
        QJsonObject      o;
        o.insert(QStringLiteral("name"), QString::fromStdString(ql.name));
        o.insert(QStringLiteral("path"), QString::fromStdString(ql.path));
        o.insert(QStringLiteral("kind"), QString::fromStdString(ql.kind));
        o.insert(QStringLiteral("language"), QString::fromStdString(ql.language));
        o.insert(QStringLiteral("text"), QString::fromStdString(ql.text));
        o.insert(QStringLiteral("truncated"), ql.truncated);
        o.insert(QStringLiteral("image_url"), QString::fromStdString(ql.imageUrl));
        o.insert(QStringLiteral("media_url"), QString::fromStdString(ql.mediaUrl));
        o.insert(QStringLiteral("thumb_id"), QString::fromStdString(ql.thumbId));
        o.insert(QStringLiteral("size_str"), QString::fromStdString(ql.sizeStr));
        o.insert(QStringLiteral("modified"), static_cast<qint64>(ql.modified));
        o.insert(QStringLiteral("mime"), QString::fromStdString(ql.mime));
        o.insert(QStringLiteral("note"), QString::fromStdString(ql.note));
        o.insert(QStringLiteral("title"), QString::fromStdString(ql.title));
        o.insert(QStringLiteral("artist"), QString::fromStdString(ql.artist));
        o.insert(QStringLiteral("album"), QString::fromStdString(ql.album));
        o.insert(QStringLiteral("page_count"), static_cast<qint64>(ql.pageCount));
        QJsonArray entriesArr;
        for (const SQuickLookEntry& entry : ql.entries) {
            QJsonObject eo;
            eo.insert(QStringLiteral("name"), QString::fromStdString(entry.name));
            eo.insert(QStringLiteral("path"), QString::fromStdString(entry.path));
            eo.insert(QStringLiteral("is_dir"), entry.isDir);
            eo.insert(QStringLiteral("icon"), QString::fromStdString(entry.icon));
            eo.insert(QStringLiteral("thumb_id"), QString::fromStdString(entry.thumbId));
            eo.insert(QStringLiteral("image_url"), QString::fromStdString(entry.imageUrl));
            entriesArr.append(eo);
        }
        o.insert(QStringLiteral("entries"), entriesArr);
        return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
    }

    void CFileInspectionController::startQuickLook(const QString& path) {
        const auto token = mDispatcher.token();
        runInteractive([this, token, path]() {
            const QString json = quickLook(path);
            CGuiDispatcher::post(token, [this, path, json]() { emit quickLookReady(path, json); });
        });
    }

    void CFileInspectionController::startQuickLookLink(const QString& sourcePath, const QString& target) {
        const auto token = mDispatcher.token();
        runInteractive([this, token, sourcePath, target]() {
            const QString resolved = QString::fromStdString(CQuickLookProvider::resolveNoteLink(std::filesystem::path(sourcePath.toStdString()), target.toStdString()));
            CGuiDispatcher::post(token, [this, sourcePath, resolved]() { emit quickLookLinkResolved(sourcePath, resolved); });
        });
    }

    void CFileInspectionController::startDirSize(const QString& key, const QString& pathsJson) {
        const auto paths = parseLocalPaths(pathsJson.toStdString());
        const auto token = mDispatcher.token();
        runBulk([this, token, key, paths]() {
            auto        isCancelled = [&]() { return !CGuiDispatcher::isAlive(token); };
            const auto  measured    = measureDetailed(paths, isCancelled);
            QJsonObject o;
            o.insert(QStringLiteral("bytes"), static_cast<qint64>(measured.bytes));
            o.insert(QStringLiteral("items"), static_cast<qint64>(measured.count));
            o.insert(QStringLiteral("text"), QString::fromStdString(formatSize(measured.bytes)));
            const QString json = QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
            CGuiDispatcher::post(token, [this, key, json]() { emit dirSizeReady(key, json); });
        });
    }

    void CFileInspectionController::startItemDetails(const QString& path) {
        const auto        token = mDispatcher.token();
        const std::string p     = path.toStdString();
        runInteractive([this, token, path, p]() {
            static const std::vector<std::string> kCols = {"dimensions", "duration", "camera", "date_taken", "artist", "album", "title", "bitrate", "codec", "pages"};
            std::vector<std::string>              paths;
            paths.push_back(p);
            const auto map = CMetadataExtractor::extractBatch(paths, kCols);
            QJsonArray arr;
            if (const auto it = map.find(p); it != map.end()) {
                for (const auto& [k, v] : it->second) {
                    if (v.empty())
                        continue;
                    QJsonObject row;
                    row.insert(QStringLiteral("label"), QString::fromStdString(k));
                    row.insert(QStringLiteral("value"), QString::fromStdString(v));
                    arr.append(row);
                }
            }
            const QString json = QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact));
            CGuiDispatcher::post(token, [this, path, json]() { emit itemDetailsReady(path, json); });
        });
    }

} // namespace loaf
