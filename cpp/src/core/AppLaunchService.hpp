#pragma once

#include "../utils/GuiDispatcher.hpp"

#include "qobject.h"
#include "qstring.h"

namespace loaf {

    // Dispatches desktop app launches, MIME default associations, terminals, scripts, templates, admin windows, and MTP temp previews.
    // Ownership: Qt parent-child owned by CLoafCore.
    class CAppLaunchService : public QObject {
        Q_OBJECT

      public:
        explicit CAppLaunchService(QObject* parent = nullptr);
        ~CAppLaunchService() override;

        void                  openItem(const QString& path);
        void                  openUri(const QString& uri);
        [[nodiscard]] QString openWithApps(const QString& path, const QString& iconTheme) const;
        [[nodiscard]] QString openWithData(const QString& path, const QString& iconTheme) const;
        [[nodiscard]] QString allOpenWithApps(const QString& iconTheme) const;
        [[nodiscard]] QString appsForMime(const QString& mime, const QString& iconTheme) const;
        [[nodiscard]] QString defaultAppFor(const QString& path) const;
        [[nodiscard]] QString userDefaultAppForMime(const QString& mime) const;
        void                  setDefaultApp(const QString& path, const QString& appId);
        void                  setDefaultMimeApp(const QString& mime, const QString& appId);
        void                  clearDefaultMimeApp(const QString& mime);
        [[nodiscard]] QString usedMimeTypes() const;
        void                  openWithApp(const QString& pathsJson, const QString& appId);
        void                  runExecutable(const QString& path);
        [[nodiscard]] bool    isRunnable(const QString& path) const;
        void                  runCustomCommand(const QString& command, const QString& targetPath);
        void                  openTerminal(const QString& dir);
        [[nodiscard]] QString availableTerminalOptionsJson(const QString& iconTheme) const;
        void                  openNewWindow(const QString& path);
        void openAsAdmin(const QString& path, const QString& fontFamily, double fontFactor, const QString& wallpaperColorsJson, bool isDark, const QString& placesJson);
        [[nodiscard]] QString templatesJson() const;
        [[nodiscard]] QString scriptsJson() const;
        void                  runScript(const QString& scriptPath, const QString& currentDir, const QString& selectedJson);
        void                  previewMtp(const QString& path);
        void                  previewAdb(const QString& path);

      signals:
        void notify(const QString& kind, const QString& text);
        void mtpPreviewReady(const QString& path);

      private:
        CGuiDispatcher mDispatcher;
    };

} // namespace loaf
