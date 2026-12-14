#include "AppearanceController.hpp"

#include "../desktop/CustomIconStore.hpp"
#include "../desktop/IconResolver.hpp"
#include "../desktop/NativeBridge.hpp"
#include "../desktop/ThemeEngine.hpp"
#include "../fs/FolderWatcher.hpp"
#include "AdminSnapshot.hpp"
#include "SettingsStore.hpp"
#include "Startup.hpp"
#include "Util.hpp"

#include "qcoreapplication.h"
#include "qdbusconnection.h"
#include "qdbusmessage.h"
#include "qdbuspendingcall.h"
#include "qfile.h"
#include "qguiapplication.h"
#include "qicon.h"
#include "qjsonarray.h"
#include "qjsondocument.h"
#include "qjsonobject.h"
#include "qstylehints.h"

#include <cstdint>
#include <fstream>
#include <functional>
#include <optional>
#include <sstream>
#include <string_view>
#include <system_error>
#include <thread>

namespace loaf {
    namespace {

        bool detectLowEndHardware() {
            const unsigned int cores = std::thread::hardware_concurrency();
            if (cores > 0 && cores <= 2)
                return true;
            std::ifstream in("/proc/meminfo");
            std::string   line;
            while (std::getline(in, line)) {
                if (line.starts_with("MemTotal:")) {
                    std::istringstream ls(line.substr(9));
                    std::uint64_t      kb = 0;
                    if (ls >> kb && kb > 0 && kb < 4ULL * 1024ULL * 1024ULL)
                        return true;
                    break;
                }
            }
            return false;
        }

        void asyncReadPortalSetting(QObject* parent, const QString& ns, const QString& key, std::move_only_function<void(QVariant)> onValue) {
            QDBusConnection bus = QDBusConnection::sessionBus();
            if (!bus.isConnected()) {
                if (onValue)
                    onValue({});
                return;
            }
            QDBusMessage call = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.portal.Desktop"), QStringLiteral("/org/freedesktop/portal/desktop"),
                                                               QStringLiteral("org.freedesktop.portal.Settings"), QStringLiteral("Read"));
            call << ns << key;
            const QDBusPendingCall pending = bus.asyncCall(call, 500);
            auto*                  watcher = new QDBusPendingCallWatcher(pending, parent);
            QObject::connect(watcher, &QDBusPendingCallWatcher::finished, watcher, [onValue = std::move(onValue)](QDBusPendingCallWatcher* self) mutable {
                const QDBusMessage reply = self->reply();
                self->deleteLater();
                if (!onValue)
                    return;
                if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) {
                    onValue({});
                    return;
                }
                QVariant outer = reply.arguments().constFirst();
                if (outer.canConvert<QDBusVariant>())
                    outer = outer.value<QDBusVariant>().variant();
                if (outer.canConvert<QDBusVariant>())
                    outer = outer.value<QDBusVariant>().variant();
                onValue(outer);
            });
        }

    } // namespace

    CAppearanceController::CAppearanceController(QObject* parent) :
        QObject(parent), mColorsDirWatcher(new CFolderWatcher(this)), mColorsTargetWatcher(new CFolderWatcher(this)), mIsDark(false),
        mWallpaperColorsJson(QString::fromStdString(CThemeEngine::readWallpaperColors())), mHostname(QString::fromStdString(CThemeEngine::readSystemHostname())),
        mDeviceType(QString::fromStdString(CThemeEngine::detectDeviceType())),
        mPcName(QString::fromStdString(CSettingsStore::get("pcName").value_or(CSettingsStore::getOr("pcCustomName", "")))), mIconTheme(QStringLiteral("hicolor")),
        mLowEndHardware(detectLowEndHardware()), mDispatcher(this) {
        QDBusConnection bus = QDBusConnection::sessionBus();
        if (bus.isConnected()) {
            bus.connect(QStringLiteral("org.freedesktop.portal.Desktop"), QStringLiteral("/org/freedesktop/portal/desktop"), QStringLiteral("org.freedesktop.portal.Settings"),
                        QStringLiteral("SettingChanged"), this, SLOT(onPortalSettingChanged(QString, QString, QDBusVariant)));
        }

        connect(mColorsDirWatcher, &CFolderWatcher::directoryChanged, this, &CAppearanceController::reloadWallpaperColors);
        connect(mColorsTargetWatcher, &CFolderWatcher::directoryChanged, this, &CAppearanceController::reloadWallpaperColors);
        syncColorsWatchers();

        std::optional<bool> qtDark;
        std::string         qtIconHint;
        if (auto* guiApp = qobject_cast<QGuiApplication*>(QCoreApplication::instance()); guiApp != nullptr) {
            if (const Qt::ColorScheme scheme = guiApp->styleHints()->colorScheme(); scheme == Qt::ColorScheme::Dark)
                qtDark = true;
            else if (scheme == Qt::ColorScheme::Light)
                qtDark = false;
            if (qtDark.has_value())
                mIsDark = *qtDark;
            qtIconHint = QIcon::themeName().toStdString();
            connect(guiApp->styleHints(), &QStyleHints::colorSchemeChanged, this, [this](Qt::ColorScheme scheme) {
                if (scheme == Qt::ColorScheme::Unknown)
                    return;
                const bool nextDark = (scheme == Qt::ColorScheme::Dark);
                if (nextDark != mIsDark) {
                    mIsDark = nextDark;
                    emit isDarkChanged();
                }
            });
        }

        // Defer portal D-Bus reads to async watchers and filesystem fallbacks to bulk lane
        // so startup probes never block the GUI thread or interactive directory scans.
        const auto token         = mDispatcher.token();
        const bool needDarkProbe = !qtDark.has_value();

        auto       applyDark = [this](bool dark) {
            if (mIsDark != dark) {
                mIsDark = dark;
                emit isDarkChanged();
            }
        };

        if (needDarkProbe) {
            asyncReadPortalSetting(this, QStringLiteral("org.freedesktop.appearance"), QStringLiteral("color-scheme"), [this, token, applyDark](const QVariant& valVar) {
                if (valVar.isValid()) {
                    bool       ok  = false;
                    const uint val = valVar.toUInt(&ok);
                    if (ok && (val == 1U || val == 2U)) {
                        applyDark(val == 1U);
                        return;
                    }
                }
                asyncReadPortalSetting(this, QStringLiteral("org.gnome.desktop.interface"), QStringLiteral("color-scheme"), [this, token, applyDark](const QVariant& gnomeVar) {
                    if (gnomeVar.isValid()) {
                        const std::string low = toLowerCopy(gnomeVar.toString().toStdString());
                        if (low.find("prefer-dark") != std::string::npos) {
                            applyDark(true);
                            return;
                        }
                        if (low.find("prefer-light") != std::string::npos) {
                            applyDark(false);
                            return;
                        }
                    }
                    runBulk([this, token]() {
                        const bool dark = CThemeEngine::detectDarkModeFromGtk().value_or(true);
                        CGuiDispatcher::post(token, [this, dark]() {
                            if (mIsDark != dark) {
                                mIsDark = dark;
                                emit isDarkChanged();
                            }
                        });
                    });
                });
            });
        }

        asyncReadPortalSetting(this, QStringLiteral("org.gnome.desktop.interface"), QStringLiteral("icon-theme"),
                               [this, token, qtIconHint = std::move(qtIconHint)](const QVariant& iconVar) mutable {
                                   std::optional<std::string> portalHint;
                                   if (iconVar.isValid()) {
                                       const std::string val = trimCopy(iconVar.toString().toStdString());
                                       if (!val.empty())
                                           portalHint = val;
                                   }
                                   runBulk([this, token, qtIconHint = std::move(qtIconHint), portalHint = std::move(portalHint)]() mutable {
                                       const QString iconTheme = QString::fromStdString(CIconResolver::systemThemeWithPortalHint(qtIconHint, std::move(portalHint)));
                                       CGuiDispatcher::post(token, [this, iconTheme]() {
                                           if (mIconTheme != iconTheme) {
                                               mIconTheme = iconTheme;
                                               emit iconThemeChanged();
                                           }
                                       });
                                   });
                               });
    }

    CAppearanceController::~CAppearanceController() {
        mDispatcher.invalidate();
    }

    void CAppearanceController::reloadWallpaperColors() {
        syncColorsWatchers();
        const QString next = QString::fromStdString(CThemeEngine::readWallpaperColors());
        if (next != mWallpaperColorsJson) {
            mWallpaperColorsJson = next;
            emit wallpaperColorsJsonChanged();
        }
    }

    void CAppearanceController::syncColorsWatchers() {
        const auto      colorsPath = CThemeEngine::colorsFilePath();
        const auto      colorsDir  = colorsPath.parent_path();
        const auto      colorsFile = colorsPath.filename().string();
        std::error_code ec;
        std::filesystem::create_directories(colorsDir, ec);
        if (!ec && std::filesystem::is_directory(colorsDir, ec)) {
            if (colorsDir != mWatchedColorsDir || colorsFile != mWatchedColorsFile) {
                mWatchedColorsDir  = colorsDir;
                mWatchedColorsFile = colorsFile;
                mColorsDirWatcher->watch(colorsDir, colorsFile);
            }
        }

        std::filesystem::path targetDir;
        std::string           targetFile;
        if (std::filesystem::exists(colorsPath, ec) && !ec) {
            const auto resolved = std::filesystem::canonical(colorsPath, ec);
            if (!ec && resolved.parent_path() != colorsDir) {
                targetDir  = resolved.parent_path();
                targetFile = resolved.filename().string();
            }
        }
        if (targetDir != mWatchedColorsTargetDir || targetFile != mWatchedColorsTargetFile) {
            mWatchedColorsTargetDir  = targetDir;
            mWatchedColorsTargetFile = targetFile;
            if (targetDir.empty())
                mColorsTargetWatcher->unwatch();
            else
                mColorsTargetWatcher->watch(targetDir, targetFile);
        }
    }

    QString CAppearanceController::wallpaperPaletteSourcesJson() const {
        return QString::fromStdString(CThemeEngine::wallpaperColorSourcesJson());
    }

    QString CAppearanceController::effectiveLanguage() const {
        const auto envLang = envLanguage();
        const auto stored  = CSettingsStore::get("language");
        return QString::fromStdString(
            resolveLanguage(envLang ? std::optional<std::string_view>(*envLang) : std::nullopt, stored ? std::optional<std::string_view>(*stored) : std::nullopt));
    }

    void CAppearanceController::setLanguage(const QString& lang) {
        CSettingsStore::set("language", lang.toStdString());
        CNativeBridge::setApplicationLanguage(lang);
    }

    QString CAppearanceController::availableLanguages() const {
        QFile f(QStringLiteral(":/loaf/settings/languages.json"));
        if (!f.open(QIODevice::ReadOnly))
            return QStringLiteral("[]");
        return QString::fromUtf8(f.readAll());
    }

    bool CAppearanceController::languageOverriddenByEnv() const {
        return envLanguage().has_value();
    }

    QString CAppearanceController::importedAdminFontFamily() const {
        if (const auto& snap = CAdminSnapshot::imported(); snap.has_value() && snap->fontFamily.has_value())
            return QString::fromStdString(*snap->fontFamily);
        return {};
    }

    double CAppearanceController::importedAdminFontFactor() const {
        if (const auto& snap = CAdminSnapshot::imported(); snap.has_value() && snap->fontFactor.has_value())
            return *snap->fontFactor;
        return 0.0;
    }

    void CAppearanceController::setPcCustomName(const QString& name) {
        const QString trimmed = name.trimmed();
        CSettingsStore::set("pcName", trimmed.toStdString());
        if (mPcName != trimmed) {
            mPcName = trimmed;
            emit pcNameChanged();
        }
    }

    QString CAppearanceController::resolveIcon(const QString& source, const QString& name) const {
        const std::string themeName = source == QLatin1StringView("system") ? mIconTheme.toStdString() : source.toStdString();
        return QString::fromStdString(CIconResolver::resolve(themeName, name.toStdString(), 32));
    }

    QString CAppearanceController::iconThemesJson() const {
        QJsonArray arr;
        for (const auto& [id, label] : CIconResolver::installedThemes()) {
            QJsonObject o;
            o.insert(QStringLiteral("id"), QString::fromStdString(id));
            o.insert(QStringLiteral("name"), QString::fromStdString(label));
            arr.append(o);
        }
        return QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact));
    }

    QString CAppearanceController::themeIconNamesJson(const QString& theme) const {
        const std::string t = theme == QLatin1StringView("system") ? mIconTheme.toStdString() : theme.toStdString();
        QJsonArray        arr;
        for (const auto& name : CIconResolver::themeIconNames(t))
            arr.append(QString::fromStdString(name));
        return QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact));
    }

    QString CAppearanceController::setCustomIconSpec(const QString& path, const QString& specJson) {
        const auto res = CCustomIconStore::setSpec(path.toStdString(), specJson.toStdString());
        return res.has_value() ? QString{} : res.error().toQString();
    }

    void CAppearanceController::clearCustomIcon(const QString& path) {
        CCustomIconStore::clear(path.toStdString());
    }

    void CAppearanceController::onPortalSettingChanged(const QString& ns, const QString& key, const QDBusVariant& value) {
        if (ns != QLatin1StringView("org.freedesktop.appearance") || key != QLatin1StringView("color-scheme"))
            return;
        QVariant inner = value.variant();
        if (inner.canConvert<QDBusVariant>())
            inner = inner.value<QDBusVariant>().variant();
        bool       ok   = false;
        const uint code = inner.toUInt(&ok);
        if (!ok || (code != 1U && code != 2U))
            return;
        const bool nextDark = (code == 1U);
        if (nextDark != mIsDark) {
            mIsDark = nextDark;
            emit isDarkChanged();
        }
    }

} // namespace loaf
