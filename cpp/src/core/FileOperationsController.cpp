#include "FileOperationsController.hpp"

#include "../desktop/CustomIconStore.hpp"
#include "../desktop/FileInfoProvider.hpp"
#include "../desktop/MetadataExtractor.hpp"
#include "../desktop/QuickLookProvider.hpp"
#include "../desktop/xdg/CollectionsStore.hpp"
#include "../fs/archive/Service.hpp"
#include "../fs/file/OperationRunner.hpp"
#include "../fs/SizeTotals.hpp"
#include "../fs/TrashService.hpp"
#include "../network/AdbFileOps.hpp"
#include "../network/AdbService.hpp"
#include "../network/NetworkService.hpp"
#include "CoreHelpers.hpp"
#include "Message.hpp"
#include "OperationTracker.hpp"
#include "Util.hpp"

#include "qjsonarray.h"
#include "qjsondocument.h"
#include "qjsonobject.h"

#include <atomic>
#include <cerrno>
#include <cstdint>
#include <fcntl.h>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <unistd.h>
#include <utility>
#include <vector>

namespace loaf {

    namespace {

        QString formatWriteErrno(int errNo, const std::filesystem::path& targetDir) {
            if (errNo == EROFS) {
                return SMessage::key(CNetworkService::isRemotePath(targetDir) ? EMessageKey::NotifyShareReadOnly : EMessageKey::NotifyReadOnly).toQString();
            }
            if (errNo == EACCES || errNo == EPERM) {
                return SMessage::key(CNetworkService::isRemotePath(targetDir) ? EMessageKey::NotifyShareReadOnly : EMessageKey::NotifyWriteForbidden).toQString();
            }
            return QString::fromStdString(std::generic_category().message(errNo));
        }

        QString formatWriteError(const SError& err, const std::filesystem::path& targetDir) {
            if (err.code == EErrorCode::PermissionDenied) {
                if (CNetworkService::isRemotePath(targetDir))
                    return SMessage::key(EMessageKey::NotifyShareReadOnly).toQString();
                if (toLowerCopy(err.message).find("read-only") != std::string::npos)
                    return SMessage::key(EMessageKey::NotifyReadOnly).toQString();
                return SMessage::key(EMessageKey::NotifyWriteForbidden).toQString();
            }
            return err.toQString();
        }

        std::vector<std::string> parseStringList(std::string_view jsonArray) {
            std::vector<std::string> out;
            const QJsonDocument      doc = QJsonDocument::fromJson(QByteArray(jsonArray.data(), static_cast<qsizetype>(jsonArray.size())));
            if (!doc.isArray())
                return out;
            for (const QJsonValue& v : doc.array()) {
                if (v.isString()) {
                    const std::string s = v.toString().toStdString();
                    if (!s.empty())
                        out.push_back(s);
                }
            }
            return out;
        }

        bool hasAnyAdbPath(const std::vector<std::string>& items, std::string_view destDir) {
            if (CAdbService::isAdbUri(destDir))
                return true;
            for (const std::string& p : items) {
                if (CAdbService::isAdbUri(p))
                    return true;
            }
            return false;
        }

        QString makeAdbCreatedJson(const std::string& createdUrl) {
            QJsonArray created;
            created.append(QString::fromStdString(createdUrl));
            QJsonObject out;
            out.insert(QStringLiteral("adb"), true);
            out.insert(QStringLiteral("created"), created);
            return QString::fromUtf8(QJsonDocument(out).toJson(QJsonDocument::Compact));
        }

    } // namespace

    CFileOperationsController::CFileOperationsController(COperationTracker* operationTracker, QObject* parent) :
        QObject(parent), mOperationTracker(operationTracker), mDispatcher(this) {}

    CFileOperationsController::~CFileOperationsController() {
        mDispatcher.invalidate();
    }

    bool CFileOperationsController::canUndo() const {
        return !mUndoBusy && mUndoStack.canUndo();
    }

    bool CFileOperationsController::canRedo() const {
        return !mUndoBusy && mUndoStack.canRedo();
    }

    bool CFileOperationsController::trashEmpty() const {
        return mTrashEmpty;
    }

    void CFileOperationsController::refreshTrashEmpty() {
        const auto token = mDispatcher.token();
        runBulk([this, token]() {
            const bool empty = CTrashService::isEmpty();
            CGuiDispatcher::post(token, [this, empty]() {
                if (mTrashEmpty == empty)
                    return;
                mTrashEmpty = empty;
                emit trashEmptyChanged();
            });
        });
    }

    void CFileOperationsController::refreshUndoSignals() {
        emit canUndoChanged();
        emit canRedoChanged();
    }

    void CFileOperationsController::transfer(const QString& pathsJson, const QString& destDir, const QString& mode, const QString& resolution) {
        const auto        rawSources = parseStringList(pathsJson.toStdString());
        const std::string destStr    = destDir.toStdString();
        if (hasAnyAdbPath(rawSources, destStr)) {
            if (rawSources.empty())
                return;
            std::shared_ptr<std::atomic<bool>> cancelFlag;
            const std::int64_t                 opId  = mOperationTracker->begin(SMessage::key(EMessageKey::OpAdbTransferring).toQString(), cancelFlag);
            const auto                         token = mDispatcher.token();
            QJsonArray                         srcArr;
            for (const std::string& s : rawSources)
                srcArr.append(QString::fromStdString(s));
            CAdbFileOps::startTransfer(
                rawSources, destStr, mode.toStdString(), resolution.toStdString(), cancelFlag,
                [this, token, opId](double prog, const QString& speed) {
                    CGuiDispatcher::post(token, [this, opId, prog, speed]() { mOperationTracker->update(opId, prog, speed); });
                },
                [this, token, opId, mode, srcArr](SAdbTransferOutcome outcome) mutable {
                    CGuiDispatcher::post(token, [this, opId, mode, srcArr, outcome = std::move(outcome)]() {
                        mOperationTracker->end(opId);
                        if (!outcome.error.empty())
                            emit notify(QStringLiteral("error"), QString::fromStdString(outcome.error));
                        QJsonArray created;
                        for (const std::string& c : outcome.created)
                            created.append(QString::fromStdString(c));
                        QJsonObject out;
                        out.insert(QStringLiteral("adb"), true);
                        out.insert(QStringLiteral("mode"), mode);
                        out.insert(QStringLiteral("sources"), srcArr);
                        out.insert(QStringLiteral("created"), created);
                        out.insert(QStringLiteral("skipped"), static_cast<int>(outcome.skipped));
                        out.insert(QStringLiteral("cancelled"), outcome.cancelled);
                        emit operationFinished(QStringLiteral("transfer"), outcome.ok, QString::fromUtf8(QJsonDocument(out).toJson(QJsonDocument::Compact)));
                    });
                });
            return;
        }

        const auto paths = parseLocalPaths(pathsJson.toStdString());
        if (paths.empty())
            return;
        const std::filesystem::path        dest(destDir.toStdString());
        const bool                         isMove = (mode == QLatin1StringView("move"));
        const bool                         isLink = (mode == QLatin1StringView("link"));
        std::shared_ptr<std::atomic<bool>> cancelFlag;
        const QString                      title = isMove ? QStringLiteral("Moving items…") : (isLink ? QStringLiteral("Linking items…") : QStringLiteral("Copying items…"));
        const std::int64_t                 opId  = mOperationTracker->begin(title, cancelFlag);
        const auto                         token = mDispatcher.token();

        runBulk([this, token, paths, dest, isMove, isLink, resolution, opId, cancelFlag]() {
            std::uint64_t totalBytes = 0;
            if (!isLink) {
                const auto measured = measureDetailed(paths, [&]() { return cancelFlag->load(std::memory_order_relaxed); });
                totalBytes          = measured.bytes;
            }
            CProgressMonitor                                                     monitor(cancelFlag, totalBytes, [this, token, opId](double prog, const QString& speed) {
                CGuiDispatcher::post(token, [this, opId, prog, speed]() { mOperationTracker->update(opId, prog, speed); });
            });

            std::vector<std::pair<std::filesystem::path, std::filesystem::path>> pairs;
            QJsonArray                                                           created;
            std::size_t                                                          skipped = 0;
            QString                                                              firstError;

            for (const auto& src : paths) {
                if (cancelFlag->load(std::memory_order_relaxed) || workerStopRequested())
                    break;
                yieldToInteractive();
                std::filesystem::path target = dest / src.filename();
                std::error_code       ec;
                const bool            exists = std::filesystem::exists(target, ec) || std::filesystem::is_symlink(target, ec);
                if (exists) {
                    if (resolution == QLatin1StringView("skip")) {
                        ++skipped;
                        continue;
                    }
                    if (resolution == QLatin1StringView("rename") || src == target) {
                        target = CFileOperationRunner::uniqueName(dest, src.filename().string());
                    }
                }

                TResult<void> res;
                if (isLink) {
                    if (exists && resolution == QLatin1StringView("replace")) {
                        res = CFileOperationRunner::replaceWithLink(src, target);
                    } else {
                        std::error_code linkEc;
                        std::filesystem::create_symlink(src, target, linkEc);
                        if (linkEc) {
                            const int  errNo = linkEc.value();
                            const auto code  = (errNo == EACCES || errNo == EPERM || errNo == EROFS) ? EErrorCode::PermissionDenied : EErrorCode::IoError;
                            res              = std::unexpected(SError{code, linkEc.message()});
                        }
                    }
                } else if (exists && resolution == QLatin1StringView("replace")) {
                    res = CFileOperationRunner::replace(src, target, isMove, monitor);
                } else if (isMove) {
                    res = CFileOperationRunner::movePath(src, target, monitor);
                } else {
                    res = CFileOperationRunner::copyTree(src, target, monitor);
                }

                if (res.has_value()) {
                    pairs.emplace_back(src, target);
                    created.append(QString::fromStdString(target.string()));
                } else if (res.error().code == EErrorCode::Cancelled) {
                    break;
                } else if (firstError.isEmpty()) {
                    firstError = formatWriteError(res.error(), dest);
                }
            }

            if (!pairs.empty() && !isLink)
                CFileOperationRunner::syncFilesystem(dest);

            const bool wasCancelled = cancelFlag->load(std::memory_order_relaxed);
            CGuiDispatcher::post(token, [this, opId, isMove, isLink, pairs = std::move(pairs), created, skipped, firstError, wasCancelled]() mutable {
                mOperationTracker->end(opId);
                if (!pairs.empty()) {
                    if (isMove)
                        mUndoStack.push(SUndoEntry{"Move", SUndoMove{std::move(pairs)}});
                    else if (!isLink)
                        mUndoStack.push(SUndoEntry{"Copy", SUndoCopy{std::move(pairs)}});
                    refreshUndoSignals();
                }
                if (!firstError.isEmpty())
                    emit notify(QStringLiteral("error"), firstError);
                QJsonObject out;
                out.insert(QStringLiteral("created"), created);
                out.insert(QStringLiteral("skipped"), static_cast<int>(skipped));
                out.insert(QStringLiteral("cancelled"), wasCancelled);
                emit operationFinished(QStringLiteral("transfer"), firstError.isEmpty() && !wasCancelled, QString::fromUtf8(QJsonDocument(out).toJson(QJsonDocument::Compact)));
            });
        });
    }

    QString CFileOperationsController::checkConflicts(const QString& pathsJson, const QString& destDir) const {
        const auto                  paths = parseLocalPaths(pathsJson.toStdString());
        const std::filesystem::path dest(destDir.toStdString());
        QJsonArray                  conflicts;
        for (const auto& src : paths) {
            const auto      dst = dest / src.filename();
            std::error_code ec;
            if (dst != src && (std::filesystem::exists(dst, ec) || std::filesystem::is_symlink(dst, ec))) {
                QJsonObject c;
                c.insert(QStringLiteral("name"), QString::fromStdString(src.filename().string()));
                c.insert(QStringLiteral("src"), QString::fromStdString(src.string()));
                c.insert(QStringLiteral("dst"), QString::fromStdString(dst.string()));
                conflicts.append(c);
            }
        }
        return QString::fromUtf8(QJsonDocument(conflicts).toJson(QJsonDocument::Compact));
    }

    void CFileOperationsController::trashItems(const QString& pathsJson) {
        const auto paths = parseLocalPaths(pathsJson.toStdString());
        if (paths.empty())
            return;
        std::shared_ptr<std::atomic<bool>> cancelFlag;
        const std::int64_t                 opId  = mOperationTracker->begin(QStringLiteral("Moving to Trash…"), cancelFlag);
        const auto                         token = mDispatcher.token();

        runBulk([this, token, paths, opId, cancelFlag]() {
            std::vector<STrashedItem> trashed;
            QJsonArray                failed;
            for (const auto& p : paths) {
                if (cancelFlag->load(std::memory_order_relaxed) || workerStopRequested())
                    break;
                yieldToInteractive();
                if (auto res = CTrashService::trash(p); res.has_value())
                    trashed.push_back(std::move(*res));
                else
                    failed.append(QString::fromStdString(p.string()));
            }
            CGuiDispatcher::post(token, [this, opId, trashed = std::move(trashed), failed]() mutable {
                mOperationTracker->end(opId);
                if (!trashed.empty()) {
                    mUndoStack.push(SUndoEntry{"Trash", SUndoTrash{std::move(trashed)}});
                    refreshUndoSignals();
                }
                refreshTrashEmpty();
                QJsonObject out;
                out.insert(QStringLiteral("failed"), failed);
                emit operationFinished(QStringLiteral("trash"), failed.isEmpty(), QString::fromUtf8(QJsonDocument(out).toJson(QJsonDocument::Compact)));
            });
        });
    }

    void CFileOperationsController::deleteItems(const QString& pathsJson) {
        const auto rawPaths = parseStringList(pathsJson.toStdString());
        if (hasAnyAdbPath(rawPaths, {})) {
            std::vector<std::string> adbPaths;
            for (const std::string& p : rawPaths) {
                if (CAdbService::isAdbUri(p))
                    adbPaths.push_back(p);
            }
            if (adbPaths.empty())
                return;
            std::shared_ptr<std::atomic<bool>> cancelFlag;
            const std::int64_t                 opId  = mOperationTracker->begin(SMessage::key(EMessageKey::OpAdbDeleting).toQString(), cancelFlag);
            const auto                         token = mDispatcher.token();
            CAdbFileOps::startDelete(std::move(adbPaths), cancelFlag, [this, token, opId](TResult<void> res) mutable {
                CGuiDispatcher::post(token, [this, opId, res = std::move(res)]() {
                    mOperationTracker->end(opId);
                    if (!res.has_value())
                        emit notify(QStringLiteral("error"), res.error().toQString());
                    QJsonObject out;
                    out.insert(QStringLiteral("adb"), true);
                    emit operationFinished(QStringLiteral("delete"), res.has_value(), QString::fromUtf8(QJsonDocument(out).toJson(QJsonDocument::Compact)));
                });
            });
            return;
        }

        const auto paths = parseLocalPaths(pathsJson.toStdString());
        if (paths.empty())
            return;
        std::shared_ptr<std::atomic<bool>> cancelFlag;
        const std::int64_t                 opId  = mOperationTracker->begin(QStringLiteral("Deleting items…"), cancelFlag);
        const auto                         token = mDispatcher.token();

        runBulk([this, token, paths, opId, cancelFlag]() {
            QString firstError;
            for (const auto& p : paths) {
                if (cancelFlag->load(std::memory_order_relaxed) || workerStopRequested())
                    break;
                yieldToInteractive();
                TResult<void> res;
                if (CTrashService::isInTrash(p)) {
                    if (const auto item = CTrashService::lookup(p))
                        res = CTrashService::erase(*item);
                    else
                        res = CFileOperationRunner::removeTree(p);
                } else {
                    res = CFileOperationRunner::removeTree(p);
                }
                if (!res.has_value() && firstError.isEmpty())
                    firstError = formatWriteError(res.error(), p.parent_path());
            }
            CGuiDispatcher::post(token, [this, opId, firstError]() {
                mOperationTracker->end(opId);
                refreshTrashEmpty();
                if (!firstError.isEmpty())
                    emit notify(QStringLiteral("error"), firstError);
                emit operationFinished(QStringLiteral("delete"), firstError.isEmpty(), QStringLiteral("{}"));
            });
        });
    }

    void CFileOperationsController::restoreItems(const QString& pathsJson) {
        const auto paths = parseLocalPaths(pathsJson.toStdString());
        if (paths.empty())
            return;
        const auto token = mDispatcher.token();
        runBulk([this, token, paths]() {
            std::size_t restored = 0;
            std::size_t renamed  = 0;
            std::string singleName;
            QString     firstError;
            for (const auto& p : paths) {
                const auto item = CTrashService::lookup(p);
                if (!item.has_value())
                    continue;
                if (const auto res = CTrashService::restore(*item); res.has_value()) {
                    ++restored;
                    if (*res != item->original)
                        ++renamed;
                    singleName = res->filename().string();
                } else if (firstError.isEmpty()) {
                    firstError = res.error().toQString();
                }
            }
            CGuiDispatcher::post(token, [this, restored, renamed, singleName, firstError]() {
                refreshTrashEmpty();
                if (!firstError.isEmpty())
                    emit notify(QStringLiteral("error"), firstError);
                else if (restored > 0)
                    emit notify(QStringLiteral("info"),
                                QString::fromStdString(restoreSuccessMessage(restored, renamed, restored == 1 ? std::optional<std::string_view>(singleName) : std::nullopt)));
                emit operationFinished(QStringLiteral("restore"), firstError.isEmpty(), QStringLiteral("{}"));
            });
        });
    }

    void CFileOperationsController::emptyTrash() {
        const auto token = mDispatcher.token();
        runBulk([this, token]() {
            const auto res = CTrashService::emptyAll();
            CGuiDispatcher::post(token, [this, res]() {
                refreshTrashEmpty();
                if (!res.has_value())
                    emit notify(QStringLiteral("error"), res.error().toQString());
                emit operationFinished(QStringLiteral("empty_trash"), res.has_value(), QStringLiteral("{}"));
            });
        });
    }

    QString CFileOperationsController::createFolder(const QString& parentDir, const QString& name) {
        const auto valid = validateName(name.toStdString());
        if (!valid.has_value())
            return valid.error().toQString();
        if (CAdbService::isAdbUri(parentDir.toStdString())) {
            const auto parentLoc = SAdbLocation::parse(parentDir.toStdString());
            if (!parentLoc)
                return SMessage::key(EMessageKey::AdbErrorInvalidUrl).toQString();
            const auto token = mDispatcher.token();
            CAdbFileOps::startCreateFolder(*parentLoc, *valid, [this, token](TResult<std::string> res) mutable {
                CGuiDispatcher::post(token, [this, res = std::move(res)]() {
                    if (!res.has_value()) {
                        emit notify(QStringLiteral("error"), res.error().toQString());
                        return;
                    }
                    emit operationFinished(QStringLiteral("create_folder"), true, makeAdbCreatedJson(*res));
                });
            });
            return {};
        }
        const auto      parent = std::filesystem::path(parentDir.toStdString());
        const auto      target = parent / *valid;
        std::error_code ec;
        if (std::filesystem::exists(target, ec))
            return QStringLiteral("An item with that name already exists");
        if (!std::filesystem::create_directory(target, ec) || ec)
            return formatWriteErrno(ec.value(), parent);
        mUndoStack.push(SUndoEntry{"New Folder", SUndoCreate{{target}}});
        refreshUndoSignals();
        return {};
    }

    QString CFileOperationsController::createFile(const QString& parentDir, const QString& name) {
        const auto valid = validateName(name.toStdString());
        if (!valid.has_value())
            return valid.error().toQString();
        if (CAdbService::isAdbUri(parentDir.toStdString())) {
            const auto parentLoc = SAdbLocation::parse(parentDir.toStdString());
            if (!parentLoc)
                return SMessage::key(EMessageKey::AdbErrorInvalidUrl).toQString();
            const auto token = mDispatcher.token();
            CAdbFileOps::startCreateFile(*parentLoc, *valid, [this, token](TResult<std::string> res) mutable {
                CGuiDispatcher::post(token, [this, res = std::move(res)]() {
                    if (!res.has_value()) {
                        emit notify(QStringLiteral("error"), res.error().toQString());
                        return;
                    }
                    emit operationFinished(QStringLiteral("create_file"), true, makeAdbCreatedJson(*res));
                });
            });
            return {};
        }
        const auto parent = std::filesystem::path(parentDir.toStdString());
        const auto target = parent / *valid;
        CScopedFd  fd(::open(target.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0644));
        if (!fd.isValid()) {
            if (errno == EEXIST)
                return QStringLiteral("An item with that name already exists");
            return formatWriteErrno(errno, parent);
        }
        if (::close(fd.release()) != 0)
            return formatWriteErrno(errno, parent);
        mUndoStack.push(SUndoEntry{"New File", SUndoCreate{{target}}});
        refreshUndoSignals();
        return {};
    }

    QString CFileOperationsController::createFromTemplate(const QString& templatePath, const QString& destDir) {
        const std::filesystem::path src(templatePath.toStdString());
        const std::filesystem::path dstDir(destDir.toStdString());
        const std::filesystem::path dst = CFileOperationRunner::uniqueName(dstDir, src.filename().string());
        CSilentMonitor              monitor;
        if (const auto res = CFileOperationRunner::copyTree(src, dst, monitor); !res.has_value())
            return formatWriteError(res.error(), dstDir);
        mUndoStack.push(SUndoEntry{"New from Template", SUndoCreate{{dst}}});
        refreshUndoSignals();
        return {};
    }

    void CFileOperationsController::startCreateFromTemplate(const QString& templatePath, const QString& destDir) {
        const std::filesystem::path src(templatePath.toStdString());
        const std::filesystem::path dstDir(destDir.toStdString());
        const auto                  token = mDispatcher.token();
        runBulk([this, token, src, dstDir, destDir]() {
            const std::filesystem::path dst = CFileOperationRunner::uniqueName(dstDir, src.filename().string());
            CSilentMonitor              monitor;
            const auto                  res = CFileOperationRunner::copyTree(src, dst, monitor);
            CGuiDispatcher::post(token, [this, destDir, dstDir, dst, res]() {
                if (!res.has_value()) {
                    emit templateCreated(destDir, QString{}, formatWriteError(res.error(), dstDir));
                    return;
                }
                mUndoStack.push(SUndoEntry{"New from Template", SUndoCreate{{dst}}});
                refreshUndoSignals();
                emit templateCreated(destDir, QString::fromStdString(dst.string()), QString{});
            });
        });
    }

    QString CFileOperationsController::createSymlink(const QString& target, const QString& linkPath) {
        const std::filesystem::path link(linkPath.toStdString());
        std::error_code             ec;
        std::filesystem::create_symlink(std::filesystem::path(target.toStdString()), link, ec);
        return ec ? formatWriteErrno(ec.value(), link.parent_path()) : QString{};
    }

    QString CFileOperationsController::renameItem(const QString& path, const QString& newName) {
        const auto valid = validateName(newName.toStdString());
        if (!valid.has_value())
            return valid.error().toQString();
        if (CAdbService::isAdbUri(path.toStdString())) {
            const auto fromLoc = SAdbLocation::parse(path.toStdString());
            if (!fromLoc)
                return SMessage::key(EMessageKey::AdbErrorInvalidUrl).toQString();
            const auto token = mDispatcher.token();
            CAdbFileOps::startRename(*fromLoc, *valid, [this, token](TResult<std::string> res) mutable {
                CGuiDispatcher::post(token, [this, res = std::move(res)]() {
                    if (!res.has_value()) {
                        emit notify(QStringLiteral("error"), res.error().toQString());
                        return;
                    }
                    emit operationFinished(QStringLiteral("rename"), true, makeAdbCreatedJson(*res));
                });
            });
            return {};
        }
        const std::filesystem::path from(path.toStdString());
        const std::filesystem::path to = from.parent_path() / *valid;
        if (from == to)
            return {};
        if (const auto res = CFileOperationRunner::renameNoReplace(from, to); !res.has_value())
            return formatWriteError(res.error(), from.parent_path());
        CCustomIconStore::moved(from.string(), to.string());
        mUndoStack.push(SUndoEntry{"Rename", SUndoRename{{{from, to}}}});
        refreshUndoSignals();
        return {};
    }

    QString CFileOperationsController::batchRename(const QString& pairsJson) {
        const QJsonDocument doc = QJsonDocument::fromJson(pairsJson.toUtf8());
        if (!doc.isArray())
            return QStringLiteral("Invalid rename list");
        std::vector<std::pair<std::filesystem::path, std::filesystem::path>> pairs;
        for (const QJsonValue& v : doc.array()) {
            const QJsonObject           o = v.toObject();
            const std::filesystem::path from(o.value(QStringLiteral("from")).toString().toStdString());
            const auto                  valid = validateName(o.value(QStringLiteral("to")).toString().toStdString());
            if (!valid.has_value())
                return valid.error().toQString();
            pairs.emplace_back(from, from.parent_path() / *valid);
        }
        if (const auto res = batchRenamePairs(pairs); !res.has_value())
            return formatWriteError(res.error(), pairs.empty() ? std::filesystem::path{} : pairs.front().first.parent_path());
        for (const auto& [from, to] : pairs)
            CCustomIconStore::moved(from.string(), to.string());
        mUndoStack.push(SUndoEntry{"Batch Rename", SUndoRename{std::move(pairs)}});
        refreshUndoSignals();
        return {};
    }

    void CFileOperationsController::undo() {
        if (mUndoBusy || !mUndoStack.canUndo())
            return;
        auto entry = mUndoStack.popUndo();
        if (!entry.has_value())
            return;
        mUndoBusy = true;
        refreshUndoSignals();
        std::shared_ptr<std::atomic<bool>> cancelFlag;
        const std::int64_t                 opId  = mOperationTracker->begin(QStringLiteral("Undoing…"), cancelFlag);
        const auto                         token = mDispatcher.token();
        runBulk([this, token, opId, entry = std::move(*entry)]() mutable {
            auto outcome = CUndoStack::executeUndo(std::move(entry));
            CGuiDispatcher::post(token, [this, opId, outcome = std::move(outcome)]() mutable {
                const auto        err   = outcome.error;
                const std::string label = outcome.label;
                mUndoStack.commitUndo(std::move(outcome));
                mUndoBusy = false;
                mOperationTracker->end(opId);
                refreshUndoSignals();
                refreshTrashEmpty();
                if (!err.has_value())
                    emit notify(QStringLiteral("info"), QString::fromStdString(label));
                else
                    emit notify(QStringLiteral("error"), err->toQString());
                emit operationFinished(QStringLiteral("undo"), !err.has_value(), QStringLiteral("{}"));
            });
        });
    }

    void CFileOperationsController::redo() {
        if (mUndoBusy || !mUndoStack.canRedo())
            return;
        auto entry = mUndoStack.popRedo();
        if (!entry.has_value())
            return;
        mUndoBusy = true;
        refreshUndoSignals();
        std::shared_ptr<std::atomic<bool>> cancelFlag;
        const std::int64_t                 opId  = mOperationTracker->begin(QStringLiteral("Redoing…"), cancelFlag);
        const auto                         token = mDispatcher.token();
        runBulk([this, token, opId, entry = std::move(*entry)]() mutable {
            auto outcome = CUndoStack::executeRedo(std::move(entry));
            CGuiDispatcher::post(token, [this, opId, outcome = std::move(outcome)]() mutable {
                const auto        err   = outcome.error;
                const std::string label = outcome.label;
                mUndoStack.commitRedo(std::move(outcome));
                mUndoBusy = false;
                mOperationTracker->end(opId);
                refreshUndoSignals();
                refreshTrashEmpty();
                if (!err.has_value())
                    emit notify(QStringLiteral("info"), QString::fromStdString(label));
                else
                    emit notify(QStringLiteral("error"), err->toQString());
                emit operationFinished(QStringLiteral("redo"), !err.has_value(), QStringLiteral("{}"));
            });
        });
    }

    void CFileOperationsController::compress(const QString& pathsJson, const QString& format, const QString& password) {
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

    void CFileOperationsController::extract(const QString& archivePath, bool intoSubfolder, const QString& password) {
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

    bool CFileOperationsController::isArchiveFile(const QString& path) const {
        return CArchiveService::kindOf(std::filesystem::path(path.toStdString())).has_value();
    }

    void CFileOperationsController::setStarred(const QString& pathsJson, bool on) {
        for (const auto& p : parseLocalPaths(pathsJson.toStdString()))
            (void)CXdgCollectionsStore::setStarred(p, on);
        emit starredChanged();
    }

    QString CFileOperationsController::setPermissions(const QString& path, int mode, bool recursive) {
        const auto res = CFileInfoProvider::setPermissions(std::filesystem::path(path.toStdString()), static_cast<std::uint32_t>(mode), recursive);
        return res.has_value() ? QString{} : res.error().toQString();
    }

    void CFileOperationsController::startSetPermissions(const QString& path, int mode, bool recursive) {
        const auto token = mDispatcher.token();
        runBulk([this, token, path, mode, recursive]() {
            const auto    res = CFileInfoProvider::setPermissions(std::filesystem::path(path.toStdString()), static_cast<std::uint32_t>(mode), recursive);
            const QString err = res.has_value() ? QString{} : res.error().toQString();
            CGuiDispatcher::post(token, [this, path, err]() { emit permissionsChanged(path, err); });
        });
    }

    QVariantMap CFileOperationsController::probePath(const QString& path) const {
        const SPathProbe probed = CFileInfoProvider::probePath(std::filesystem::path(path.toStdString()));
        return {
            {QStringLiteral("exists"), probed.exists},
            {QStringLiteral("is_dir"), probed.isDir},
            {QStringLiteral("parent"), QString::fromStdString(probed.parent)},
        };
    }

    QString CFileOperationsController::itemInfo(const QString& path) const {
        return QString::fromUtf8(QJsonDocument(CFileInfoProvider::itemInfo(std::filesystem::path(path.toStdString()))).toJson(QJsonDocument::Compact));
    }

    QString CFileOperationsController::quickLook(const QString& path) const {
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

    void CFileOperationsController::startQuickLook(const QString& path) {
        const auto token = mDispatcher.token();
        runInteractive([this, token, path]() {
            const QString json = quickLook(path);
            CGuiDispatcher::post(token, [this, path, json]() { emit quickLookReady(path, json); });
        });
    }

    void CFileOperationsController::startQuickLookLink(const QString& sourcePath, const QString& target) {
        const auto token = mDispatcher.token();
        runInteractive([this, token, sourcePath, target]() {
            const QString resolved = QString::fromStdString(CQuickLookProvider::resolveNoteLink(std::filesystem::path(sourcePath.toStdString()), target.toStdString()));
            CGuiDispatcher::post(token, [this, sourcePath, resolved]() { emit quickLookLinkResolved(sourcePath, resolved); });
        });
    }

    void CFileOperationsController::startDirSize(const QString& key, const QString& pathsJson) {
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

    void CFileOperationsController::startItemDetails(const QString& path) {
        const auto        token = mDispatcher.token();
        const std::string p     = path.toStdString();
        runInteractive([this, token, path, p]() {
            const std::vector<std::string> cols = {"dimensions", "duration", "camera", "date_taken", "artist", "album", "title", "bitrate", "codec", "pages"};
            const auto                     map  = CMetadataExtractor::extractBatch({p}, cols);
            QJsonArray                     arr;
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
