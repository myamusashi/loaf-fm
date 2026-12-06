#include "view_prefs_controller.hpp"

#include "../core/settings_store.hpp"

#include "qjsondocument.h"
#include "qjsonobject.h"

namespace loaf {

    namespace {

        constexpr std::string_view kUniversalKey = "viewPrefsUniversal";
        constexpr std::string_view kDirsKey      = "viewPrefsDirs";

        QString                    mapToJson(const QVariantMap& map) {
            return QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(map)).toJson(QJsonDocument::Compact));
        }

        QVariantMap parseObject(const std::optional<std::string>& raw, bool& ok) {
            ok = false;
            if (!raw.has_value() || raw->empty())
                return {};
            const QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromRawData(raw->data(), static_cast<qsizetype>(raw->size())));
            if (!doc.isObject())
                return {};
            ok = true;
            return doc.object().toVariantMap();
        }

    } // namespace

    CViewPrefsController::CViewPrefsController(QObject* parent) : QObject(parent) {}

    QString CViewPrefsController::parentPath(const QString& path) {
        if (path.size() <= 1)
            return {};
        const qsizetype slash = path.lastIndexOf(QLatin1Char('/'));
        return slash <= 0 ? QStringLiteral("/") : path.left(slash);
    }

    QVariantMap CViewPrefsController::resolveEntry(const QString& path) const {
        QString current = path;
        while (!current.isEmpty()) {
            const auto it = mDirs.constFind(current);
            if (it != mDirs.constEnd()) {
                const QVariantMap entry = it.value().toMap();
                if (entry.value(QStringLiteral("mode")).toString() != QLatin1StringView("parent"))
                    return entry;
            }
            if (current == QLatin1StringView("/"))
                return {};
            current = parentPath(current);
        }
        return {};
    }

    void CViewPrefsController::saveUniversal() const {
        if (!mLoaded)
            return;
        CSettingsStore::set(kUniversalKey, mapToJson(mUniversal).toStdString());
    }

    void CViewPrefsController::saveDirs() {
        while (mDirOrder.size() > kMaxDirs) {
            const QString oldest = mDirOrder.takeFirst();
            mDirs.remove(oldest);
        }
        if (!mLoaded)
            return;
        CSettingsStore::set(kDirsKey, mapToJson(mDirs).toStdString());
    }

    void CViewPrefsController::load(const QVariantMap& fallbackUniversal) {
        mLoaded         = false;
        bool hasStoredU = false;
        mUniversal      = parseObject(CSettingsStore::get(kUniversalKey), hasStoredU);

        bool hasStoredD = false;
        mDirs           = parseObject(CSettingsStore::get(kDirsKey), hasStoredD);
        mDirOrder       = mDirs.keys();

        mLoaded = true;
        if (!hasStoredU) {
            mUniversal = fallbackUniversal;
            saveUniversal();
        }
        emit prefsChanged();
    }

    QVariantMap CViewPrefsController::scopeFor(const QString& path, const QString& locationKind) const {
        QVariantMap resolved = mUniversal;
        if (locationKind == QLatin1StringView("dir")) {
            const QVariantMap entry = resolveEntry(path);
            if (entry.value(QStringLiteral("mode")).toString() == QLatin1StringView("dir"))
                resolved = entry.value(QStringLiteral("prefs")).toMap();
        }
        if (resolved.value(QStringLiteral("view")).toString() == QLatin1StringView("bookshelf"))
            resolved.insert(QStringLiteral("view"), QStringLiteral("grid"));
        return resolved;
    }

    void CViewPrefsController::refreshMode(const QString& path, const QString& locationKind) {
        QString nextMode = QStringLiteral("universal");
        if (locationKind == QLatin1StringView("dir")) {
            const auto it = mDirs.constFind(path);
            nextMode      = (it != mDirs.constEnd()) ? it.value().toMap().value(QStringLiteral("mode")).toString() : QStringLiteral("parent");
        }
        if (mMode != nextMode) {
            mMode = nextMode;
            emit modeChanged();
        }
    }

    void CViewPrefsController::setPreference(const QString& locationKind, const QString& path, const QVariantMap& liveSnapshot, const QString& key, const QVariant& value) {
        const bool    isDir    = (locationKind == QLatin1StringView("dir"));
        const auto    it       = isDir ? mDirs.constFind(path) : mDirs.constEnd();
        const bool    hasSelf  = (it != mDirs.constEnd());
        const QString selfMode = hasSelf ? it.value().toMap().value(QStringLiteral("mode")).toString() : QString{};

        if (hasSelf && selfMode == QLatin1StringView("dir")) {
            QVariantMap entry = it.value().toMap();
            QVariantMap prefs = entry.value(QStringLiteral("prefs")).toMap();
            prefs.insert(key, value);
            entry.insert(QStringLiteral("prefs"), prefs);
            mDirs.insert(path, entry);
            saveDirs();
        } else if (hasSelf && selfMode == QLatin1StringView("universal")) {
            mUniversal.insert(key, value);
            saveUniversal();
        } else if (isDir) {
            QVariantMap prefs = liveSnapshot;
            prefs.insert(key, value);
            mDirs.insert(path,
                         QVariantMap{
                             {QStringLiteral("mode"), QStringLiteral("dir")},
                             {QStringLiteral("prefs"), prefs},
                         });
            if (!mDirOrder.contains(path))
                mDirOrder.append(path);
            saveDirs();
        } else {
            mUniversal.insert(key, value);
            saveUniversal();
        }
        refreshMode(path, locationKind);
        emit prefsChanged();
    }

    void CViewPrefsController::setMode(const QString& locationKind, const QString& path, const QVariantMap& liveSnapshot, const QString& mode) {
        if (locationKind != QLatin1StringView("dir"))
            return;
        const auto it = mDirs.constFind(path);
        if (it != mDirs.constEnd()) {
            QVariantMap entry = it.value().toMap();
            entry.insert(QStringLiteral("mode"), mode);
            mDirs.insert(path, entry);
        } else {
            mDirs.insert(path,
                         QVariantMap{
                             {QStringLiteral("mode"), mode},
                             {QStringLiteral("prefs"), liveSnapshot},
                         });
            if (!mDirOrder.contains(path))
                mDirOrder.append(path);
        }
        saveDirs();
        refreshMode(path, locationKind);
        emit prefsChanged();
    }

} // namespace loaf
