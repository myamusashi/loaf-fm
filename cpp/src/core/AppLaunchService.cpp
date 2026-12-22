#include "AppLaunchService.hpp"

#include "../desktop/DesktopAppRegistry.hpp"
#include "../desktop/DesktopIntegration.hpp"
#include "../desktop/DesktopLauncher.hpp"
#include "../desktop/IconResolver.hpp"
#include "../desktop/TerminalResolver.hpp"
#include "../desktop/xdg/CollectionsStore.hpp"
#include "../desktop/xdg/UserDirs.hpp"
#include "../network/AdbService.hpp"
#include "../network/MtpService.hpp"
#include "AdminSnapshot.hpp"
#include "CoreHelpers.hpp"
#include "Message.hpp"

#include "qcoreapplication.h"
#include "qdesktopservices.h"
#include "qjsonarray.h"
#include "qjsondocument.h"
#include "qjsonobject.h"
#include "qmimedatabase.h"
#include "qprocess.h"
#include "qstandardpaths.h"
#include "qurl.h"

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <vector>

namespace loaf {
    namespace {

        QJsonObject appToJson(const SDesktopApp& app, std::string_view iconTheme) {
            QJsonObject o;
            o.insert(QStringLiteral("id"), QString::fromStdString(app.id));
            o.insert(QStringLiteral("name"), QString::fromStdString(app.name));
            const std::string resolved = app.icon.empty() ? std::string{} : CIconResolver::resolve(iconTheme, app.icon, 24);
            o.insert(QStringLiteral("icon"), QString::fromStdString(resolved));
            return o;
        }

        QJsonArray menuFilesToJson(const std::vector<SMenuFile>& items) {
            QJsonArray arr;
            for (const auto& item : items) {
                QJsonObject o;
                o.insert(QStringLiteral("name"), QString::fromStdString(item.name));
                o.insert(QStringLiteral("path"), QString::fromStdString(item.path));
                if (!item.children.empty())
                    o.insert(QStringLiteral("children"), menuFilesToJson(item.children));
                arr.append(o);
            }
            return arr;
        }

    } // namespace

    CAppLaunchService::CAppLaunchService(QObject* parent) : QObject(parent), mDispatcher(this) {}

    CAppLaunchService::~CAppLaunchService() {
        mDispatcher.invalidate();
    }

    void CAppLaunchService::openItem(const QString& path) {
        if (CAdbService::isAdbUri(path.toStdString())) {
            const auto parsed = SAdbLocation::parse(path.toStdString());
            if (!parsed) {
                emit notify(QStringLiteral("error"), SMessage::key(EMessageKey::AdbErrorInvalidUrl).toQString());
                return;
            }
            const auto token = mDispatcher.token();
            emit       notify(QStringLiteral("info"), SMessage::key(EMessageKey::OpAdbDownloading).toQString());
            CAdbService::startPullToTemp(*parsed, [this, token, name = parsed->title()](TResult<std::filesystem::path> res) mutable {
                CGuiDispatcher::post(token, [this, name = std::move(name), res = std::move(res)]() {
                    if (!res.has_value()) {
                        emit notify(QStringLiteral("error"), res.error().toQString());
                        return;
                    }
                    openItem(QString::fromStdString(res->string()));
                    emit notify(QStringLiteral("info"), SMessage::key(EMessageKey::OutcomeAdbOpened).text(name).toQString());
                });
            });
            return;
        }
        const std::filesystem::path p(path.toStdString());
        const QString               mime = QMimeDatabase().mimeTypeForFile(path).name();
        CXdgCollectionsStore::addRecent(p, mime.toStdString());
        if (const auto app = CDesktopAppRegistry::defaultFor(mime.toStdString())) {
            if (const auto res = CDesktopIntegration::launchApp(*app, {p}); res.has_value())
                return;
        }
        QDesktopServices::openUrl(QUrl::fromLocalFile(path));
    }

    void CAppLaunchService::openUri(const QString& uri) {
        QDesktopServices::openUrl(QUrl(uri));
    }

    QString CAppLaunchService::openWithApps(const QString& path, const QString& iconTheme) const {
        const std::string mime  = QMimeDatabase().mimeTypeForFile(path).name().toStdString();
        const std::string theme = iconTheme.toStdString();
        QJsonArray        arr;
        for (const auto& app : CDesktopAppRegistry::appsForMime(mime))
            arr.append(appToJson(app, theme));
        return QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact));
    }

    QString CAppLaunchService::openWithData(const QString& path, const QString& iconTheme) const {
        const std::string mime  = QMimeDatabase().mimeTypeForFile(path).name().toStdString();
        const std::string theme = iconTheme.toStdString();
        QJsonArray        rec;
        for (const auto& app : CDesktopAppRegistry::appsForMime(mime))
            rec.append(appToJson(app, theme));
        const auto  def = CDesktopAppRegistry::defaultFor(mime);
        QJsonObject o;
        o.insert(QStringLiteral("recommended"), rec);
        o.insert(QStringLiteral("recent"), QJsonArray{});
        o.insert(QStringLiteral("defaultId"), def ? QString::fromStdString(def->id) : QString{});
        o.insert(QStringLiteral("hasOthers"), true);
        return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
    }

    QString CAppLaunchService::allOpenWithApps(const QString& iconTheme) const {
        const std::string theme = iconTheme.toStdString();
        QJsonArray        arr;
        for (const auto& app : CDesktopAppRegistry::allApps()) {
            if (!app.noDisplay)
                arr.append(appToJson(app, theme));
        }
        return QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact));
    }

    QString CAppLaunchService::appsForMime(const QString& mime, const QString& iconTheme) const {
        const std::string theme = iconTheme.toStdString();
        QJsonArray        arr;
        for (const auto& app : CDesktopAppRegistry::appsForMime(mime.toStdString()))
            arr.append(appToJson(app, theme));
        return QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact));
    }

    QString CAppLaunchService::defaultAppFor(const QString& path) const {
        const std::string mime = QMimeDatabase().mimeTypeForFile(path).name().toStdString();
        if (const auto app = CDesktopAppRegistry::defaultFor(mime))
            return QString::fromStdString(app->id);
        return {};
    }

    QString CAppLaunchService::userDefaultAppForMime(const QString& mime) const {
        if (const auto id = CDesktopAppRegistry::userDefaultApp(mime.toStdString()))
            return QString::fromStdString(*id);
        return {};
    }

    void CAppLaunchService::setDefaultApp(const QString& path, const QString& appId) {
        const std::string mime = QMimeDatabase().mimeTypeForFile(path).name().toStdString();
        setDefaultMimeApp(QString::fromStdString(mime), appId);
    }

    void CAppLaunchService::setDefaultMimeApp(const QString& mime, const QString& appId) {
        if (const auto res = CDesktopAppRegistry::setDefaultApp(mime.toStdString(), appId.toStdString()); !res.has_value())
            emit notify(QStringLiteral("error"), res.error().toQString());
    }

    void CAppLaunchService::clearDefaultMimeApp(const QString& mime) {
        if (const auto res = CDesktopAppRegistry::clearDefaultApp(mime.toStdString()); !res.has_value())
            emit notify(QStringLiteral("error"), res.error().toQString());
    }

    QString CAppLaunchService::usedMimeTypes() const {
        struct SMimeEntry {
            const char* mime;
            const char* label;
            const char* icon;
            bool        archive;
        };
        static constexpr SMimeEntry kCommon[] = {
            {"text/plain", "Plain Text", "file-text", false},     {"application/pdf", "PDF Document", "file-pdf", false},
            {"image/png", "PNG Image", "image", false},           {"image/jpeg", "JPEG Image", "image", false},
            {"video/mp4", "MP4 Video", "video", false},           {"audio/mpeg", "MP3 Audio", "music", false},
            {"application/zip", "ZIP Archive", "file-zip", true},
        };
        QJsonArray arr;
        for (const auto& m : kCommon) {
            QJsonObject o;
            o.insert(QStringLiteral("mime"), QString::fromLatin1(m.mime));
            o.insert(QStringLiteral("label"), QString::fromLatin1(m.label));
            o.insert(QStringLiteral("icon"), QString::fromLatin1(m.icon));
            o.insert(QStringLiteral("archive"), m.archive);
            arr.append(o);
        }
        return QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact));
    }

    void CAppLaunchService::openWithApp(const QString& pathsJson, const QString& appId) {
        const auto app = CDesktopAppRegistry::findApp(appId.toStdString());
        if (!app.has_value()) {
            emit notify(QStringLiteral("error"), QStringLiteral("Application not found"));
            return;
        }
        const auto paths = parseLocalPaths(pathsJson.toStdString());
        if (const auto res = CDesktopIntegration::launchApp(*app, paths); !res.has_value())
            emit notify(QStringLiteral("error"), res.error().toQString());
    }

    void CAppLaunchService::runExecutable(const QString& path) {
        const std::filesystem::path p(path.toStdString());
        QProcess::startDetached(path, {}, QString::fromStdString(p.parent_path().string()));
    }

    bool CAppLaunchService::isRunnable(const QString& path) const {
        struct stat st{};
        if (::stat(path.toUtf8().constData(), &st) != 0)
            return false;
        return S_ISREG(st.st_mode) && ((st.st_mode & 0111) != 0);
    }

    void CAppLaunchService::runCustomCommand(const QString& command, const QString& targetPath) {
        const std::string cmd = command.toStdString();
        if (CDesktopLauncher::usesShellSyntax(cmd)) {
            const std::string script = CDesktopLauncher::commandScript(cmd);
            QProcess::startDetached(QStringLiteral("/bin/sh"), {QStringLiteral("-c"), QString::fromStdString(script), QStringLiteral("loaf"), targetPath});
            return;
        }
        auto tokens = CDesktopLauncher::tokenize(cmd);
        if (tokens.empty())
            return;
        const QString prog        = QString::fromStdString(tokens.front());
        const QString targetUri   = QUrl::fromLocalFile(targetPath).toString();
        bool          substituted = false;
        QStringList   args;
        for (std::size_t i = 1; i < tokens.size(); ++i) {
            const std::string& tok = tokens[i];
            if (tok == "%f" || tok == "%F") {
                args.append(targetPath);
                substituted = true;
            } else if (tok == "%u" || tok == "%U") {
                args.append(targetUri);
                substituted = true;
            } else {
                args.append(QString::fromStdString(tok));
            }
        }
        if (!substituted)
            args.append(targetPath);
        QProcess::startDetached(prog, args);
    }

    void CAppLaunchService::openTerminal(const QString& dir) {
        if (const auto res = CTerminalResolver::openTerminalIn(std::filesystem::path(dir.toStdString())); !res.has_value())
            emit notify(QStringLiteral("error"), res.error().toQString());
    }

    QString CAppLaunchService::availableTerminalOptionsJson(const QString& iconTheme) const {
        return QString::fromStdString(CTerminalResolver::availableTerminalOptionsJson(iconTheme.toStdString()));
    }

    void CAppLaunchService::openNewWindow(const QString& path) {
        const QString exe = QCoreApplication::applicationFilePath();
        QStringList   args{QStringLiteral("--new-window")};
        if (!path.isEmpty())
            args.append(path);
        QProcess::startDetached(exe, args);
    }

    void CAppLaunchService::openAsAdmin(const QString& path, const QString& fontFamily, double fontFactor, const QString& wallpaperColorsJson, bool isDark,
                                        const QString& placesJson) {
        const QString pkexec = QStandardPaths::findExecutable(QStringLiteral("pkexec"));
        if (pkexec.isEmpty()) {
            emit notify(QStringLiteral("error"), QStringLiteral("pkexec is not installed"));
            return;
        }
        const auto        snapRes  = CAdminSnapshot::build(wallpaperColorsJson.isEmpty() ? std::nullopt : std::optional<std::string>(wallpaperColorsJson.toStdString()), isDark,
                                                   fontFamily.isEmpty() ? std::nullopt : std::optional<std::string>(fontFamily.toStdString()),
                                                   fontFactor > 0.0 ? std::optional<double>(fontFactor) : std::nullopt,
                                                   placesJson.isEmpty() ? std::nullopt : std::optional<std::string>(placesJson.toStdString()));
        const std::string snapJson = snapRes.has_value() ? *snapRes : std::string(R"({"version":1,"settings":{}})");
        const auto        spec     = buildAdminCommand(std::filesystem::path(pkexec.toStdString()), std::filesystem::path(QCoreApplication::applicationFilePath().toStdString()),
                                                       std::filesystem::path(path.toStdString()), snapJson);
        QStringList       args;
        for (const auto& a : spec.args)
            args.append(QString::fromStdString(a));
        QProcess::startDetached(QString::fromStdString(spec.program.string()), args);
    }

    QString CAppLaunchService::templatesJson() const {
        return QString::fromUtf8(QJsonDocument(menuFilesToJson(CXdgUserDirs::templates())).toJson(QJsonDocument::Compact));
    }

    QString CAppLaunchService::scriptsJson() const {
        return QString::fromUtf8(QJsonDocument(menuFilesToJson(CXdgUserDirs::scripts())).toJson(QJsonDocument::Compact));
    }

    void CAppLaunchService::runScript(const QString& scriptPath, const QString& currentDir, const QString& selectedJson) {
        const auto selected = parseLocalPaths(selectedJson.toStdString());
        if (const auto res = CXdgUserDirs::runScript(std::filesystem::path(scriptPath.toStdString()), std::filesystem::path(currentDir.toStdString()), selected); !res.has_value())
            emit notify(QStringLiteral("error"), res.error().toQString());
    }

    void CAppLaunchService::previewMtp(const QString& path) {
        if (CAdbService::isAdbUri(path.toStdString())) {
            previewAdb(path);
            return;
        }
        const auto parsed = SMtpLocation::parse(path.toStdString());
        if (!parsed) {
            emit notify(QStringLiteral("error"), QStringLiteral("Invalid MTP file path"));
            return;
        }
        const auto token = mDispatcher.token();
        CMtpService::startDownloadToTemp(*parsed, [this, token](TResult<std::filesystem::path> res) mutable {
            CGuiDispatcher::post(token, [this, res = std::move(res)]() {
                if (res.has_value())
                    emit mtpPreviewReady(QString::fromStdString(res->string()));
                else
                    emit notify(QStringLiteral("error"), res.error().toQString());
            });
        });
    }

    void CAppLaunchService::previewAdb(const QString& path) {
        const auto parsed = SAdbLocation::parse(path.toStdString());
        if (!parsed) {
            emit notify(QStringLiteral("error"), SMessage::key(EMessageKey::AdbErrorInvalidUrl).toQString());
            return;
        }
        const auto token = mDispatcher.token();
        CAdbService::startPullToTemp(*parsed, [this, token](TResult<std::filesystem::path> res) mutable {
            CGuiDispatcher::post(token, [this, res = std::move(res)]() {
                if (res.has_value())
                    emit mtpPreviewReady(QString::fromStdString(res->string()));
                else
                    emit notify(QStringLiteral("error"), res.error().toQString());
            });
        });
    }

} // namespace loaf
