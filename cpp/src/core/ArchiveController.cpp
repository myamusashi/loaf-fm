#include "ArchiveController.hpp"

#include "../fs/archive/Service.hpp"
#include "../fs/file/OperationRunner.hpp"
#include "CoreHelpers.hpp"
#include "OperationTracker.hpp"

#include "qjsonarray.h"
#include "qjsondocument.h"
#include "qjsonobject.h"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace loaf {

    CArchiveController::CArchiveController(COperationTracker* operationTracker, QObject* parent) : QObject(parent), mOperationTracker(operationTracker), mDispatcher(this) {}

    CArchiveController::~CArchiveController() {
        mDispatcher.invalidate();
    }

    void CArchiveController::compress(const QString& pathsJson, const QString& format, const QString& password) {
        const auto paths = parseLocalPaths(pathsJson.toStdString());
        if (paths.empty())
            return;
        const std::filesystem::path        parent  = paths.front().parent_path();
        const std::string                  base    = paths.size() == 1 ? paths.front().filename().string() : std::string("Archive");
        const std::string                  ext     = (format == QLatin1StringView("zip_encrypted")) ? std::string("zip") : format.toStdString();
        const std::filesystem::path        archive = CFileOperationRunner::uniqueName(parent, base + "." + ext);
        std::shared_ptr<std::atomic<bool>> cancelFlag;
        const std::int64_t                 opId  = mOperationTracker->begin(QStringLiteral("Compressing…"), cancelFlag);
        const auto                         token = mDispatcher.token();

        CArchiveService::startCompress(archive, paths, format.toStdString(), password.toStdString(), cancelFlag, [this, token, opId, archive](TResult<void> res) mutable {
            CGuiDispatcher::post(token, [this, opId, res = std::move(res), archive]() {
                mOperationTracker->end(opId);
                QJsonObject out;
                if (res.has_value()) {
                    QJsonArray created;
                    created.append(QString::fromStdString(archive.string()));
                    out.insert(QStringLiteral("created"), created);
                } else if (res.error().code != EErrorCode::Cancelled) {
                    emit notify(QStringLiteral("error"), res.error().toQString());
                }
                emit operationFinished(QStringLiteral("compress"), res.has_value(), QString::fromUtf8(QJsonDocument(out).toJson(QJsonDocument::Compact)));
            });
        });
    }

    void CArchiveController::extract(const QString& archivePath, bool intoSubfolder, const QString& password) {
        const std::filesystem::path        archive(archivePath.toStdString());
        const std::filesystem::path        targetDir = archive.parent_path();
        std::shared_ptr<std::atomic<bool>> cancelFlag;
        const std::int64_t                 opId  = mOperationTracker->begin(QStringLiteral("Extracting…"), cancelFlag);
        const auto                         token = mDispatcher.token();

        CArchiveService::startExtractSafely(archive, targetDir, intoSubfolder, password.toStdString(), static_cast<std::uint64_t>(opId), cancelFlag,
                                            [this, token, opId, archive, intoSubfolder, password](TResult<std::vector<std::filesystem::path>> res) mutable {
                                                CGuiDispatcher::post(token, [this, opId, res = std::move(res), archive, intoSubfolder, password]() {
                                                    mOperationTracker->end(opId);
                                                    QJsonObject out;
                                                    if (res.has_value()) {
                                                        QJsonArray created;
                                                        for (const auto& p : *res)
                                                            created.append(QString::fromStdString(p.string()));
                                                        out.insert(QStringLiteral("created"), created);
                                                    } else if (res.error().code == EErrorCode::NeedPassword) {
                                                        QJsonObject req;
                                                        req.insert(QStringLiteral("kind"), QStringLiteral("archive"));
                                                        req.insert(QStringLiteral("archive"), QString::fromStdString(archive.string()));
                                                        req.insert(QStringLiteral("into_subfolder"), intoSubfolder);
                                                        req.insert(QStringLiteral("error"), !password.isEmpty());
                                                        emit passwordRequired(QString::fromUtf8(QJsonDocument(req).toJson(QJsonDocument::Compact)));
                                                    } else if (res.error().code != EErrorCode::Cancelled) {
                                                        emit notify(QStringLiteral("error"), res.error().toQString());
                                                    }
                                                    emit operationFinished(QStringLiteral("extract"), res.has_value(),
                                                                           QString::fromUtf8(QJsonDocument(out).toJson(QJsonDocument::Compact)));
                                                });
                                            });
    }

    bool CArchiveController::isArchiveFile(const QString& path) const {
        return CArchiveService::kindOf(std::filesystem::path(path.toStdString())).has_value();
    }

} // namespace loaf
