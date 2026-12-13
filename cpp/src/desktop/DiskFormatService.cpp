#include "DiskFormatService.hpp"

#include "../core/Message.hpp"

#include "qcoreapplication.h"
#include "qdbusargument.h"
#include "qdbusconnection.h"
#include "qdbusextratypes.h"
#include "qpointer.h"
#include "qvariant.h"

#include <chrono>
#include <cmath>
#include <memory>
#include <utility>

namespace loaf {
    namespace {

        void scrubPassphrase(std::string& secret) noexcept {
            volatile char* ptr = secret.data();
            for (std::size_t i = 0; i < secret.size(); ++i)
                ptr[i] = '\0';
            secret.clear();
        }

        std::vector<std::string> demarshalObjectPathList(const QVariant& value) {
            std::vector<std::string> out;
            if (!value.isValid())
                return out;
            if (value.userType() == qMetaTypeId<QDBusArgument>()) {
                const QDBusArgument arg = value.value<QDBusArgument>();
                arg.beginArray();
                while (!arg.atEnd()) {
                    QDBusObjectPath path;
                    arg >> path;
                    out.push_back(path.path().toStdString());
                }
                arg.endArray();
                return out;
            }
            for (const QDBusObjectPath& path : value.value<QList<QDBusObjectPath>>())
                out.push_back(path.path().toStdString());
            return out;
        }

        double computeEtaSeconds(std::uint64_t expectedEndTimeUsec) {
            if (expectedEndTimeUsec == 0)
                return -1.0;
            const auto nowUsec = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::system_clock::now().time_since_epoch()).count());
            if (expectedEndTimeUsec <= nowUsec)
                return 0.0;
            return static_cast<double>(expectedEndTimeUsec - nowUsec) / 1'000'000.0;
        }

        std::string devicePathForObject(const SUdisksSnapshot& snapshot, std::string_view objPath) {
            for (const SUdisksBlock& blk : snapshot.blocks) {
                if (blk.objectPath == objPath)
                    return blk.device;
            }
            return {};
        }

        struct SFormatSession {
            SFormatRequest                  request;
            SResolvedFormatTarget           resolved;
            CDiskFormatService::TProgressFn onProgress;
            CDiskFormatService::TFinishedFn onFinished;
            QPointer<CUdisksJobWatcher>     jobWatcher;
            EFormatPhase                    currentPhase = EFormatPhase::Preparing;
            std::string                     formattedObjectPath;
            bool                            finished = false;

            ~SFormatSession() {
                scrubPassphrase(request.passphrase);
                stopWatcher();
            }

            void stopWatcher() {
                if (jobWatcher) {
                    jobWatcher->stop();
                    jobWatcher->deleteLater();
                    jobWatcher.clear();
                }
            }

            void emitPhase(EFormatPhase phase, double progress = -1.0, double rate = 0.0, double eta = -1.0, bool cancelable = false, std::string jobPath = {}) {
                currentPhase = phase;
                if (onProgress) {
                    onProgress(SFormatProgress{
                        .phase           = phase,
                        .progress        = progress,
                        .rateBytesPerSec = rate,
                        .etaSeconds      = eta,
                        .cancelable      = cancelable,
                        .jobObjectPath   = std::move(jobPath),
                    });
                }
            }

            void finish(TResult<SFormatOutcome> result) {
                if (finished)
                    return;
                finished = true;
                scrubPassphrase(request.passphrase);
                stopWatcher();
                if (onFinished)
                    onFinished(std::move(result));
            }
        };

        void unmountNext(std::shared_ptr<SFormatSession> session, std::size_t idx, std::move_only_function<void()> onDone);
        void lockNext(std::shared_ptr<SFormatSession> session, std::size_t idx, std::move_only_function<void()> onDone);
        void executeFormatSteps(std::shared_ptr<SFormatSession> session);
        void maybeRemountAndComplete(std::shared_ptr<SFormatSession> session);

        void unmountNext(std::shared_ptr<SFormatSession> session, std::size_t idx, std::move_only_function<void()> onDone) {
            if (idx >= session->resolved.unmountDevices.size()) {
                onDone();
                return;
            }
            session->emitPhase(EFormatPhase::Unmounting);
            CUdisksClient::startUnmount(session->resolved.unmountDevices[idx], [session, idx, onDone = std::move(onDone)](TResult<void> res) mutable {
                if (!res.has_value()) {
                    session->finish(std::unexpected(std::move(res.error())));
                    return;
                }
                unmountNext(std::move(session), idx + 1, std::move(onDone));
            });
        }

        void lockNext(std::shared_ptr<SFormatSession> session, std::size_t idx, std::move_only_function<void()> onDone) {
            if (idx >= session->resolved.lockDevices.size()) {
                onDone();
                return;
            }
            session->emitPhase(EFormatPhase::Unmounting);
            CUdisksClient::startLock(session->resolved.lockDevices[idx], [session, idx, onDone = std::move(onDone)](TResult<void> res) mutable {
                if (!res.has_value()) {
                    session->finish(std::unexpected(std::move(res.error())));
                    return;
                }
                lockNext(std::move(session), idx + 1, std::move(onDone));
            });
        }

        void attachJobWatcher(const std::shared_ptr<SFormatSession>& session, const std::string& targetObjPath) {
            session->stopWatcher();
            QCoreApplication* app = QCoreApplication::instance();
            if (app == nullptr)
                return;
            std::weak_ptr<SFormatSession> weakSession = session;
            auto*                         watcher     = new CUdisksJobWatcher(
                targetObjPath,
                [weakSession](const std::string& jobPath, double progress, double rate, double eta, bool cancelable) {
                    if (const auto s = weakSession.lock(); s && !s->finished)
                        s->emitPhase(s->currentPhase, progress, rate, eta, cancelable, jobPath);
                },
                app);
            session->jobWatcher = watcher;
            watcher->start();
        }

        SUdisksFormatOptions buildFilesystemOptions(SFormatRequest& req, bool updatePartType, bool includeEraseZero) {
            const SFormatFilesystemSpec* spec = CDiskFormatService::findFilesystemSpec(req.fsType);
            SUdisksFormatOptions         opts;
            opts.label               = req.label;
            opts.eraseZero           = includeEraseZero && req.eraseZero;
            opts.takeOwnership       = (spec != nullptr && spec->takeOwnership);
            opts.updatePartitionType = updatePartType;
            if (req.encryptLuks2) {
                opts.encryptType       = "luks2";
                opts.encryptPassphrase = std::move(req.passphrase);
                scrubPassphrase(req.passphrase);
            }
            return opts;
        }

        void executeFormatSteps(std::shared_ptr<SFormatSession> session) {
            if (session->request.scope == EFormatScope::WholeDisk) {
                attachJobWatcher(session, session->resolved.diskObjectPath);
                session->emitPhase(EFormatPhase::Partitioning);
                SUdisksFormatOptions tableOpts;
                tableOpts.eraseZero = session->request.eraseZero;
                const std::string tableType(CDiskFormatService::tableSchemeName(session->request.partitionTable));
                CUdisksClient::startFormat(session->resolved.diskObjectPath, tableType, std::move(tableOpts), [session](TResult<void> tableRes) mutable {
                    if (!tableRes.has_value()) {
                        session->finish(std::unexpected(std::move(tableRes.error())));
                        return;
                    }
                    session->emitPhase(EFormatPhase::Formatting);
                    // Disk was already zeroed if requested during table creation; avoid erasing twice.
                    SUdisksFormatOptions fsOpts = buildFilesystemOptions(session->request, false, false);
                    CUdisksClient::startCreatePartitionAndFormat(session->resolved.diskObjectPath, session->request.fsType, std::move(fsOpts),
                                                                 [session](TResult<std::string> partRes) mutable {
                                                                     if (!partRes.has_value()) {
                                                                         session->finish(std::unexpected(std::move(partRes.error())));
                                                                         return;
                                                                     }
                                                                     session->formattedObjectPath = std::move(*partRes);
                                                                     maybeRemountAndComplete(std::move(session));
                                                                 });
                });
                return;
            }

            attachJobWatcher(session, session->resolved.objectPath);
            session->emitPhase(EFormatPhase::Formatting);
            SUdisksFormatOptions fsOpts = buildFilesystemOptions(session->request, session->resolved.isPartition, true);
            CUdisksClient::startFormat(session->resolved.objectPath, session->request.fsType, std::move(fsOpts), [session](TResult<void> fmtRes) mutable {
                if (!fmtRes.has_value()) {
                    session->finish(std::unexpected(std::move(fmtRes.error())));
                    return;
                }
                session->formattedObjectPath = session->resolved.objectPath;
                maybeRemountAndComplete(std::move(session));
            });
        }

        void maybeRemountAndComplete(std::shared_ptr<SFormatSession> session) {
            session->stopWatcher();
            auto buildOutcome = [&session](std::string devicePath, std::string mountPoint, std::string warningJson) -> SFormatOutcome {
                return SFormatOutcome{
                    .formattedDevice = devicePath.empty() ? session->resolved.device : std::move(devicePath),
                    .mountPoint      = std::move(mountPoint),
                    .fsType          = session->request.fsType,
                    .label           = session->request.label,
                    .encrypted       = session->request.encryptLuks2,
                    .warningJson     = std::move(warningJson),
                };
            };

            CUdisksClient::startListObjects([session, buildOutcome](TResult<SUdisksSnapshot> snapRes) mutable {
                std::string formattedDev   = session->resolved.device;
                std::string mountTargetObj = session->formattedObjectPath;
                if (snapRes.has_value()) {
                    if (const std::string dev = devicePathForObject(*snapRes, session->formattedObjectPath); !dev.empty())
                        formattedDev = dev;
                    if (session->request.encryptLuks2) {
                        mountTargetObj.clear();
                        for (const SUdisksBlock& blk : snapRes->blocks) {
                            if (blk.objectPath == session->formattedObjectPath && !blk.cleartextPath.empty() && blk.cleartextPath != "/") {
                                mountTargetObj = blk.cleartextPath;
                                break;
                            }
                        }
                    }
                }

                if (!session->request.remountAfter) {
                    session->finish(buildOutcome(std::move(formattedDev), {}, {}));
                    return;
                }
                if (mountTargetObj.empty()) {
                    session->finish(buildOutcome(std::move(formattedDev), {}, SMessage::key(EMessageKey::FormatErrorRemountFailed).toJsonString()));
                    return;
                }
                session->emitPhase(EFormatPhase::Remounting);
                CUdisksClient::startMount(mountTargetObj, [session, formattedDev = std::move(formattedDev), buildOutcome](TResult<std::string> mountRes) mutable {
                    if (!mountRes.has_value()) {
                        session->finish(buildOutcome(std::move(formattedDev), {}, SMessage::key(EMessageKey::FormatErrorRemountFailed).toJsonString()));
                        return;
                    }
                    session->finish(buildOutcome(std::move(formattedDev), std::move(*mountRes), {}));
                });
            });
        }

    } // namespace

    CUdisksJobWatcher::CUdisksJobWatcher(std::string targetObjectPath, TJobUpdateFn onUpdate, QObject* parent) :
        QObject(parent), mTargetObjectPath(std::move(targetObjectPath)), mOnUpdate(std::move(onUpdate)) {}

    CUdisksJobWatcher::~CUdisksJobWatcher() {
        stop();
    }

    void CUdisksJobWatcher::start() {
        if (mConnected)
            return;
        QDBusConnection bus = QDBusConnection::systemBus();
        if (!bus.isConnected())
            return;
        bus.connect(QStringLiteral("org.freedesktop.UDisks2"), QStringLiteral("/org/freedesktop/UDisks2"), QStringLiteral("org.freedesktop.DBus.ObjectManager"),
                    QStringLiteral("InterfacesAdded"), this, SLOT(onInterfacesAdded(QDBusMessage)));
        bus.connect(QStringLiteral("org.freedesktop.UDisks2"), QString{}, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"), this,
                    SLOT(onPropertiesChanged(QDBusMessage)));
        mConnected = true;
    }

    void CUdisksJobWatcher::stop() {
        if (!mConnected)
            return;
        QDBusConnection bus = QDBusConnection::systemBus();
        bus.disconnect(QStringLiteral("org.freedesktop.UDisks2"), QStringLiteral("/org/freedesktop/UDisks2"), QStringLiteral("org.freedesktop.DBus.ObjectManager"),
                       QStringLiteral("InterfacesAdded"), this, SLOT(onInterfacesAdded(QDBusMessage)));
        bus.disconnect(QStringLiteral("org.freedesktop.UDisks2"), QString{}, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"), this,
                       SLOT(onPropertiesChanged(QDBusMessage)));
        mConnected = false;
    }

    void CUdisksJobWatcher::onInterfacesAdded(const QDBusMessage& message) {
        if (message.arguments().size() < 2)
            return;
        const std::string objPath = message.arguments().at(0).value<QDBusObjectPath>().path().toStdString();
        if (!objPath.starts_with("/org/freedesktop/UDisks2/jobs/"))
            return;
        const QVariant second = message.arguments().at(1);
        if (second.userType() != qMetaTypeId<QDBusArgument>())
            return;

        const QDBusArgument ifaces = second.value<QDBusArgument>();
        ifaces.beginMap();
        while (!ifaces.atEnd()) {
            ifaces.beginMapEntry();
            QString     ifaceName;
            QVariantMap props;
            ifaces >> ifaceName >> props;
            ifaces.endMapEntry();
            if (ifaceName == QLatin1StringView("org.freedesktop.UDisks2.Job")) {
                const std::vector<std::string> objs = demarshalObjectPathList(props.value(QStringLiteral("Objects")));
                for (const std::string& obj : objs) {
                    if (obj == mTargetObjectPath || obj.starts_with(mTargetObjectPath)) {
                        mActiveJobPath = objPath;
                        inspectJobProperties(objPath, props);
                        break;
                    }
                }
            }
        }
        ifaces.endMap();
    }

    void CUdisksJobWatcher::onPropertiesChanged(const QDBusMessage& message) {
        if (mActiveJobPath.empty() || message.path().toStdString() != mActiveJobPath || message.arguments().size() < 2)
            return;
        if (message.arguments().at(0).toString() != QLatin1StringView("org.freedesktop.UDisks2.Job"))
            return;
        const QVariant changed = message.arguments().at(1);
        if (changed.userType() != qMetaTypeId<QDBusArgument>())
            return;
        QVariantMap props;
        changed.value<QDBusArgument>() >> props;
        inspectJobProperties(mActiveJobPath, props);
    }

    void CUdisksJobWatcher::inspectJobProperties(const std::string& jobPath, const QVariantMap& props) {
        if (!mOnUpdate)
            return;
        double progress = -1.0;
        if (props.contains(QStringLiteral("Progress"))) {
            const double raw = props.value(QStringLiteral("Progress")).toDouble();
            if (!props.contains(QStringLiteral("ProgressValid")) || props.value(QStringLiteral("ProgressValid")).toBool()) {
                if (std::isfinite(raw) && raw >= 0.0 && raw <= 1.0)
                    progress = raw;
            }
        }
        const double rate       = props.contains(QStringLiteral("Rate")) ? static_cast<double>(props.value(QStringLiteral("Rate")).toULongLong()) : 0.0;
        const double eta        = props.contains(QStringLiteral("ExpectedEndTime")) ? computeEtaSeconds(props.value(QStringLiteral("ExpectedEndTime")).toULongLong()) : -1.0;
        const bool   cancelable = props.value(QStringLiteral("Cancelable"), true).toBool();
        mOnUpdate(jobPath, progress, rate, eta, cancelable);
    }

    void CDiskFormatService::probeFilesystems(std::move_only_function<void(std::vector<SFormatFilesystemSpec>)> onFinished) {
        struct SProbeState {
            std::vector<SFormatFilesystemSpec>                                specs     = CDiskFormatService::supportedFilesystems();
            std::size_t                                                       remaining = 0;
            std::move_only_function<void(std::vector<SFormatFilesystemSpec>)> done;
        };
        auto state       = std::make_shared<SProbeState>();
        state->remaining = state->specs.size();
        state->done      = std::move(onFinished);
        for (std::size_t i = 0; i < state->specs.size(); ++i) {
            const std::string fsId = state->specs[i].id;
            CUdisksClient::startCanFormat(fsId, [state, i](TResult<SUdisksCanFormatResult> res) mutable {
                if (res.has_value()) {
                    state->specs[i].available      = res->available;
                    state->specs[i].missingUtility = std::move(res->missingUtility);
                }
                if (--state->remaining == 0 && state->done)
                    state->done(std::move(state->specs));
            });
        }
    }

    void CDiskFormatService::startFormat(SFormatRequest request, TProgressFn onProgress, TFinishedFn onFinished) {
        if (const auto valid = validateRequest(request); !valid.has_value()) {
            scrubPassphrase(request.passphrase);
            if (onFinished)
                onFinished(std::unexpected(valid.error()));
            return;
        }
        if (const auto normLabel = validateLabel(request.fsType, request.label); normLabel.has_value())
            request.label = *normLabel;

        auto session        = std::make_shared<SFormatSession>();
        session->request    = std::move(request);
        session->onProgress = std::move(onProgress);
        session->onFinished = std::move(onFinished);
        session->emitPhase(EFormatPhase::Preparing);

        CUdisksClient::startListObjects([session](TResult<SUdisksSnapshot> snapRes) mutable {
            if (!snapRes.has_value()) {
                session->finish(std::unexpected(std::move(snapRes.error())));
                return;
            }
            auto resolved = resolveFormatTarget(*snapRes, session->request.scope, session->request.targetDevice);
            if (!resolved.has_value()) {
                session->finish(std::unexpected(std::move(resolved.error())));
                return;
            }
            session->resolved = std::move(*resolved);
            unmountNext(session, 0, [session]() mutable {
                lockNext(session, 0, [session]() mutable {
                    session->emitPhase(EFormatPhase::Authorizing);
                    executeFormatSteps(std::move(session));
                });
            });
        });
    }

    void CDiskFormatService::cancelJob(std::string jobObjectPath) {
        if (jobObjectPath.empty())
            return;
        CUdisksClient::startCancelJob(std::move(jobObjectPath), {});
    }

} // namespace loaf
