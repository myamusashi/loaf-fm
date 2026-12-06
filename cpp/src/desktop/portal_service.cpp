#include "portal_service.hpp"

#include "../core/util.hpp"

#include "native_bridge.hpp"

#include "qcoreapplication.h"
#include "qdbusconnection.h"
#include "qdbusmetatype.h"
#include "qguiapplication.h"
#include "qjsonarray.h"
#include "qjsondocument.h"
#include "qloggingcategory.h"
#include "qmimedatabase.h"
#include "qtimer.h"
#include "qwindow.h"

#include <algorithm>
#include <cctype>
#include <format>

namespace loaf {

    Q_LOGGING_CATEGORY(lcPortal, "loaf.portal")

    namespace {

        void sendReply(const QDBusMessage& message, uint response, const QVariantMap& results) {
            QDBusMessage reply = message.createReply();
            reply << response << results;
            QDBusConnection::sessionBus().send(reply);
        }

        QByteArray demarshalBytes(const QVariant& value) {
            if (value.userType() == qMetaTypeId<QDBusArgument>()) {
                QByteArray bytes;
                value.value<QDBusArgument>() >> bytes;
                return bytes;
            }
            return value.toByteArray();
        }

        QList<QByteArray> demarshalBytesList(const QVariant& value) {
            if (value.userType() == qMetaTypeId<QDBusArgument>()) {
                QList<QByteArray>   list;
                const QDBusArgument arg = value.value<QDBusArgument>();
                arg.beginArray();
                while (!arg.atEnd()) {
                    QByteArray bytes;
                    arg >> bytes;
                    list.append(bytes);
                }
                arg.endArray();
                return list;
            }
            return value.value<QList<QByteArray>>();
        }

        QString pathFromBytes(QByteArray bytes) {
            while (bytes.endsWith('\0'))
                bytes.chop(1);
            return QString::fromUtf8(bytes);
        }

        QJsonObject filterToJson(const SPortalFilter& filter) {
            QJsonArray           patterns;
            QStringList          mimeExtensions;
            static QMimeDatabase mimeDb;
            for (const SPortalPattern& pattern : filter.patterns) {
                const char* kind = pattern.kind == 1 ? "mime" : "glob";
                patterns.append(QJsonArray{QLatin1StringView(kind), pattern.pattern});
                if (pattern.kind == 1) {
                    const QMimeType mime = mimeDb.mimeTypeForName(pattern.pattern);
                    if (mime.isValid()) {
                        const QString preferred = mime.preferredSuffix();
                        if (!preferred.isEmpty()) {
                            const QString dotExt = QLatin1Char('.') + preferred.toLower();
                            if (!mimeExtensions.contains(dotExt))
                                mimeExtensions.append(dotExt);
                        }
                        for (const QString& suffix : mime.suffixes()) {
                            if (suffix.isEmpty())
                                continue;
                            const QString dotExt = QLatin1Char('.') + suffix.toLower();
                            if (!mimeExtensions.contains(dotExt))
                                mimeExtensions.append(dotExt);
                        }
                    }
                }
            }
            QJsonObject out{{QStringLiteral("name"), filter.name}, {QStringLiteral("patterns"), patterns}};
            if (!mimeExtensions.isEmpty())
                out.insert(QStringLiteral("mime_extensions"), QJsonArray::fromStringList(mimeExtensions));
            return out;
        }

        QJsonArray filtersToJson(const QList<SPortalFilter>& filters) {
            QJsonArray out;
            for (const SPortalFilter& filter : filters)
                out.append(filterToJson(filter));
            return out;
        }

        QJsonArray choicesToJson(const QList<SPortalChoice>& choices) {
            QJsonArray out;
            for (const SPortalChoice& choice : choices) {
                QJsonArray values;
                for (const SPortalChoicePair& value : choice.values)
                    values.append(QJsonObject{{QStringLiteral("id"), value.id}, {QStringLiteral("label"), value.label}});
                out.append(QJsonObject{
                    {QStringLiteral("label"), choice.label},
                    {QStringLiteral("id"), choice.id},
                    {QStringLiteral("values"), values},
                    {QStringLiteral("selected"), choice.selected},
                });
            }
            return out;
        }

        template <typename T>
        T demarshal(const QVariant& value) {
            if (value.userType() != qMetaTypeId<QDBusArgument>())
                return T{};
            return qdbus_cast<T>(value.value<QDBusArgument>());
        }

        QString buildRequestJson(const QString& kind, const QString& handle, const QString& appId, const QString& parentWindow, const QString& title, const QVariantMap& options) {
            QJsonObject spec;
            spec.insert(QStringLiteral("kind"), kind);
            spec.insert(QStringLiteral("handle"), handle);
            spec.insert(QStringLiteral("app_id"), appId);
            spec.insert(QStringLiteral("parent_window"), parentWindow);
            spec.insert(QStringLiteral("title"), title);
            if (options.contains(QStringLiteral("accept_label")))
                spec.insert(QStringLiteral("accept_label"), options.value(QStringLiteral("accept_label")).toString());
            if (options.contains(QStringLiteral("modal")))
                spec.insert(QStringLiteral("modal"), options.value(QStringLiteral("modal")).toBool());
            if (kind == QLatin1StringView("open")) {
                if (options.contains(QStringLiteral("multiple")))
                    spec.insert(QStringLiteral("multiple"), options.value(QStringLiteral("multiple")).toBool());
                if (options.contains(QStringLiteral("directory")))
                    spec.insert(QStringLiteral("directory"), options.value(QStringLiteral("directory")).toBool());
            }

            const QList<SPortalFilter> filters = demarshal<QList<SPortalFilter>>(options.value(QStringLiteral("filters")));
            if (!filters.isEmpty())
                spec.insert(QStringLiteral("filters"), filtersToJson(filters));
            if (options.contains(QStringLiteral("current_filter"))) {
                const SPortalFilter current = demarshal<SPortalFilter>(options.value(QStringLiteral("current_filter")));
                if (!current.name.isEmpty())
                    spec.insert(QStringLiteral("current_filter"), filterToJson(current));
            }
            const QList<SPortalChoice> choices = demarshal<QList<SPortalChoice>>(options.value(QStringLiteral("choices")));
            if (!choices.isEmpty())
                spec.insert(QStringLiteral("choices"), choicesToJson(choices));

            const QString folder = pathFromBytes(demarshalBytes(options.value(QStringLiteral("current_folder"))));
            if (!folder.isEmpty())
                spec.insert(QStringLiteral("current_folder"), folder);
            if (kind == QLatin1StringView("save")) {
                if (options.contains(QStringLiteral("current_name")))
                    spec.insert(QStringLiteral("current_name"), options.value(QStringLiteral("current_name")).toString());
                const QString file = pathFromBytes(demarshalBytes(options.value(QStringLiteral("current_file"))));
                if (!file.isEmpty())
                    spec.insert(QStringLiteral("current_file"), file);
            }
            if (kind == QLatin1StringView("save-files")) {
                const QList<QByteArray> files = demarshalBytesList(options.value(QStringLiteral("files")));
                QJsonArray              names;
                for (const QByteArray& file : files)
                    names.append(pathFromBytes(file));
                if (!files.isEmpty())
                    spec.insert(QStringLiteral("files"), names);
            }
            return QString::fromUtf8(QJsonDocument(spec).toJson(QJsonDocument::Compact));
        }

        QVariantMap resultsFromJson(const QString& json) {
            QVariantMap       results;
            const QJsonObject object = QJsonDocument::fromJson(json.toUtf8()).object();
            if (object.isEmpty())
                return results;

            QStringList uris;
            for (const QString& path : object.value(QStringLiteral("uris")).toVariant().toStringList()) {
                if (path.startsWith(QLatin1StringView("file://")))
                    uris.append(path);
                else
                    uris.append(QString::fromStdString(portal::pathToFileUri(path.toStdString())));
            }
            if (!uris.isEmpty())
                results.insert(QStringLiteral("uris"), uris);

            QList<SPortalChoicePair> choices;
            for (const QJsonValue& value : object.value(QStringLiteral("choices")).toArray()) {
                const QJsonArray pair = value.toArray();
                if (pair.size() >= 2)
                    choices.append({pair.at(0).toString(), pair.at(1).toString()});
            }
            if (!choices.isEmpty())
                results.insert(QStringLiteral("choices"), QVariant::fromValue(choices));

            const QJsonObject filterObject = object.value(QStringLiteral("current_filter")).toObject();
            if (!filterObject.isEmpty()) {
                SPortalFilter filter;
                filter.name = filterObject.value(QStringLiteral("name")).toString();
                for (const QJsonValue& value : filterObject.value(QStringLiteral("patterns")).toArray()) {
                    const QJsonArray pattern = value.toArray();
                    if (pattern.size() < 2)
                        continue;
                    const uint kind = pattern.at(0) == QLatin1StringView("glob") ? 0U : (pattern.at(0) == QLatin1StringView("mime") ? 1U : 2U);
                    filter.patterns.append({kind, pattern.at(1).toString()});
                }
                results.insert(QStringLiteral("current_filter"), QVariant::fromValue(filter));
            }
            return results;
        }

    } // namespace

    QDBusArgument& operator<<(QDBusArgument& argument, const SPortalPattern& pattern) {
        argument.beginStructure();
        argument << pattern.kind << pattern.pattern;
        argument.endStructure();
        return argument;
    }

    const QDBusArgument& operator>>(const QDBusArgument& argument, SPortalPattern& pattern) {
        argument.beginStructure();
        argument >> pattern.kind >> pattern.pattern;
        argument.endStructure();
        return argument;
    }

    QDBusArgument& operator<<(QDBusArgument& argument, const SPortalFilter& filter) {
        argument.beginStructure();
        argument << filter.name << filter.patterns;
        argument.endStructure();
        return argument;
    }

    const QDBusArgument& operator>>(const QDBusArgument& argument, SPortalFilter& filter) {
        argument.beginStructure();
        argument >> filter.name >> filter.patterns;
        argument.endStructure();
        return argument;
    }

    QDBusArgument& operator<<(QDBusArgument& argument, const SPortalChoicePair& pair) {
        argument.beginStructure();
        argument << pair.id << pair.label;
        argument.endStructure();
        return argument;
    }

    const QDBusArgument& operator>>(const QDBusArgument& argument, SPortalChoicePair& pair) {
        argument.beginStructure();
        argument >> pair.id >> pair.label;
        argument.endStructure();
        return argument;
    }

    QDBusArgument& operator<<(QDBusArgument& argument, const SPortalChoice& choice) {
        argument.beginStructure();
        argument << choice.label << choice.id << choice.values << choice.selected;
        argument.endStructure();
        return argument;
    }

    const QDBusArgument& operator>>(const QDBusArgument& argument, SPortalChoice& choice) {
        argument.beginStructure();
        argument >> choice.label >> choice.id >> choice.values >> choice.selected;
        argument.endStructure();
        return argument;
    }

    CPortalService::CPortalService(CNativeBridge* nativeBridge) : QObject(nativeBridge), mNativeBridge(nativeBridge) {
        qDBusRegisterMetaType<SPortalPattern>();
        qDBusRegisterMetaType<QList<SPortalPattern>>();
        qDBusRegisterMetaType<SPortalFilter>();
        qDBusRegisterMetaType<QList<SPortalFilter>>();
        qDBusRegisterMetaType<SPortalChoicePair>();
        qDBusRegisterMetaType<QList<SPortalChoicePair>>();
        qDBusRegisterMetaType<SPortalChoice>();
        qDBusRegisterMetaType<QList<SPortalChoice>>();
    }

    void CPortalService::setPortalOnly(bool portalOnly) {
        mPortalOnly = portalOnly;
    }

    bool CPortalService::registerService() {
        auto* host = new QObject(this);
        new CPortalFileChooserAdaptor(host, this);
        QDBusConnection bus = QDBusConnection::sessionBus();
        if (bus.registerService(QStringLiteral("org.freedesktop.impl.portal.desktop.loaf"))) {
            if (bus.registerObject(QStringLiteral("/org/freedesktop/portal/desktop"), host, QDBusConnection::ExportAdaptors))
                return true;
            bus.unregisterService(QStringLiteral("org.freedesktop.impl.portal.desktop.loaf"));
        }
        host->deleteLater();
        return false;
    }

    std::optional<CPortalService::SPendingRequest> CPortalService::takePending(const QString& handle) {
        const auto it = mPending.constFind(handle);
        if (it == mPending.constEnd())
            return std::nullopt;
        SPendingRequest taken = *it;
        mPending.erase(it);
        return taken;
    }

    void CPortalService::start(const QString& kind, const QDBusObjectPath& handle, const QString& appId, const QString& parentWindow, const QString& title,
                               const QVariantMap& options, const QDBusMessage& message) {
        constexpr qsizetype kMaxPendingRequests = 32;
        message.setDelayedReply(true);
        const QString handlePath = handle.path();
        if (!portal::isValidDbusRequestHandle(handlePath.toStdString())) {
            qCWarning(lcPortal) << "rejecting invalid portal request handle:" << handlePath;
            sendReply(message, 2, QVariantMap());
            return;
        }
        if (mPending.size() >= kMaxPendingRequests) {
            qCWarning(lcPortal) << "rejecting portal request: pending limit reached";
            sendReply(message, 2, QVariantMap());
            return;
        }
        if (mPending.contains(handlePath)) {
            qCWarning(lcPortal) << "rejecting duplicate portal request handle:" << handlePath;
            sendReply(message, 2, QVariantMap());
            return;
        }

        const QString     requestJson = buildRequestJson(kind, handlePath, appId, parentWindow, title, options);
        const std::string normalized  = portal::normalizeRequestJson(requestJson.toStdString());
        const QJsonObject envelope    = QJsonDocument::fromJson(QByteArray::fromStdString(normalized)).object();
        if (!envelope.value(QStringLiteral("ok")).toBool(false)) {
            qCWarning(lcPortal) << "rejecting portal" << kind << "request:" << envelope.value(QStringLiteral("error")).toString();
            sendReply(message, 2, QVariantMap());
            return;
        }
        const QString spec = QString::fromUtf8(QJsonDocument(envelope.value(QStringLiteral("spec")).toObject()).toJson(QJsonDocument::Compact));

        mPending.insert(handlePath, SPendingRequest{message, nullptr});
        beginRequest(handlePath, spec);
    }

    void CPortalService::beginRequest(const QString& handle, const QString& spec) {
        auto* host = new QObject(this);
        new CPortalRequestAdaptor(host, this, handle);
        if (!QDBusConnection::sessionBus().registerObject(handle, host, QDBusConnection::ExportAdaptors)) {
            qCWarning(lcPortal) << "could not export portal request object at" << handle;
            if (auto pending = takePending(handle))
                sendReply(pending->reply, 2, QVariantMap());
            host->deleteLater();
            return;
        }
        if (auto it = mPending.find(handle); it != mPending.end())
            it->requestObject = host;
        Q_EMIT pickerRequested(handle, spec);
    }

    void CPortalService::respond(const QString& handle, uint code, const QString& resultsJson) {
        auto pending = takePending(handle);
        if (!pending)
            return;
        sendReply(pending->reply, code, resultsFromJson(resultsJson));
        finishRequest(handle, pending->requestObject, false);
    }

    void CPortalService::closeRequest(const QString& handle) {
        auto pending = takePending(handle);
        if (!pending)
            return;
        sendReply(pending->reply, 2, QVariantMap());
        finishRequest(handle, pending->requestObject, true);
    }

    void CPortalService::finishRequest(const QString& handle, QObject* requestObject, bool dismissed) {
        QDBusConnection::sessionBus().unregisterObject(handle, QDBusConnection::UnregisterNode);
        if (requestObject != nullptr)
            requestObject->deleteLater();
        if (dismissed)
            Q_EMIT pickerDismissed(handle);
        if (mPortalOnly)
            QTimer::singleShot(300, this, &CPortalService::quitIfIdle);
    }

    void CPortalService::quitIfIdle() {
        if (!mPending.isEmpty())
            return;
        for (const QWindow* window : QGuiApplication::topLevelWindows()) {
            if (window->isVisible())
                return;
        }
        QCoreApplication::quit();
    }

    CPortalFileChooserAdaptor::CPortalFileChooserAdaptor(QObject* host, CPortalService* service) : QDBusAbstractAdaptor(host), mService(service) {}

    uint CPortalFileChooserAdaptor::version() const {
        return 4;
    }

    void CPortalFileChooserAdaptor::OpenFile(const QDBusObjectPath& handle, const QString& appId, const QString& parentWindow, const QString& title, const QVariantMap& options,
                                             const QDBusMessage& message) {
        mService->start(QStringLiteral("open"), handle, appId, parentWindow, title, options, message);
    }

    void CPortalFileChooserAdaptor::SaveFile(const QDBusObjectPath& handle, const QString& appId, const QString& parentWindow, const QString& title, const QVariantMap& options,
                                             const QDBusMessage& message) {
        mService->start(QStringLiteral("save"), handle, appId, parentWindow, title, options, message);
    }

    void CPortalFileChooserAdaptor::SaveFiles(const QDBusObjectPath& handle, const QString& appId, const QString& parentWindow, const QString& title, const QVariantMap& options,
                                              const QDBusMessage& message) {
        mService->start(QStringLiteral("save-files"), handle, appId, parentWindow, title, options, message);
    }

    CPortalRequestAdaptor::CPortalRequestAdaptor(QObject* host, CPortalService* service, const QString& handle) : QDBusAbstractAdaptor(host), mService(service), mHandle(handle) {}

    void CPortalRequestAdaptor::Close(const QDBusMessage& message) {
        Q_UNUSED(message);
        mService->closeRequest(mHandle);
    }

} // namespace loaf
