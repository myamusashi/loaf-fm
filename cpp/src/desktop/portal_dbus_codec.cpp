#include "portal_dbus_codec.hpp"

#include "portal_filter.hpp"

#include "qbytearray.h"
#include "qdbusmetatype.h"
#include "qjsonarray.h"
#include "qjsondocument.h"
#include "qjsonobject.h"
#include "qmimedatabase.h"
#include "qstringlist.h"

namespace loaf {

    namespace {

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
            if (!value.isValid())
                return T{};
            if (value.userType() == qMetaTypeId<QDBusArgument>())
                return qdbus_cast<T>(value.value<QDBusArgument>());
            if (value.canConvert<T>())
                return value.value<T>();
            return T{};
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
        argument << choice.id << choice.label << choice.values << choice.selected;
        argument.endStructure();
        return argument;
    }

    const QDBusArgument& operator>>(const QDBusArgument& argument, SPortalChoice& choice) {
        argument.beginStructure();
        argument >> choice.id >> choice.label >> choice.values >> choice.selected;
        argument.endStructure();
        return argument;
    }

    void CPortalDbusCodec::registerMetaTypes() {
        qDBusRegisterMetaType<SPortalPattern>();
        qDBusRegisterMetaType<QList<SPortalPattern>>();
        qDBusRegisterMetaType<SPortalFilter>();
        qDBusRegisterMetaType<QList<SPortalFilter>>();
        qDBusRegisterMetaType<SPortalChoicePair>();
        qDBusRegisterMetaType<QList<SPortalChoicePair>>();
        qDBusRegisterMetaType<SPortalChoice>();
        qDBusRegisterMetaType<QList<SPortalChoice>>();
    }

    QJsonObject CPortalDbusCodec::buildRequestObject(const QString& kind, const QString& handle, const QString& appId, const QString& parentWindow, const QString& title,
                                                     const QVariantMap& options) {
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
            if (!current.name.isEmpty() || !current.patterns.isEmpty())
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
        return spec;
    }

    QString CPortalDbusCodec::buildRequestJson(const QString& kind, const QString& handle, const QString& appId, const QString& parentWindow, const QString& title,
                                               const QVariantMap& options) {
        return QString::fromUtf8(QJsonDocument(buildRequestObject(kind, handle, appId, parentWindow, title, options)).toJson(QJsonDocument::Compact));
    }

    QVariantMap CPortalDbusCodec::resultsFromJson(const QString& json) {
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

} // namespace loaf
