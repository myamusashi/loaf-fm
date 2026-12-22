#pragma once

#include "qobject.h"
#include "qstring.h"
#include "qstringlist.h"
#include "qvariant.h"

namespace loaf {

    // Session persistence/restoration, state sanitization, tab title derivation, and path-bar URL parsing.
    // Ownership: QML-parented when instantiated in main.qml, or C++-parented in tests.
    class CSessionController : public QObject {
        Q_OBJECT

      public:
        explicit CSessionController(QObject* parent = nullptr);

        Q_INVOKABLE void                      saveSession(const QVariantList& tabs, int currentTab, int width, int height, bool maximized, bool sidebarExpanded) const;
        [[nodiscard]] Q_INVOKABLE QVariantMap loadSession(const QString& homeDir, const QString& pcTitle, const QString& settingsTitle, bool isAdmin) const;
        [[nodiscard]] Q_INVOKABLE QString     sanitizeState(const QString& stateJson, const QString& homeDir) const;
        [[nodiscard]] Q_INVOKABLE QString     titleFromState(const QString& stateJson, const QString& homeDir) const;
        [[nodiscard]] Q_INVOKABLE QString     resolveSavedDestination(const QString& stateJson, const QString& homeDir) const;
        [[nodiscard]] Q_INVOKABLE QVariantMap parseLocationInput(const QString& rawInput, const QStringList& settingsSlugs) const;
    };

} // namespace loaf
