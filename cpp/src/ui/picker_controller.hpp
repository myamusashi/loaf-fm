#pragma once

#include "qobject.h"
#include "qstring.h"
#include "qstringlist.h"
#include "qvariant.h"

namespace loaf {

    // State, filter/choice initialization, save-extension rewriting, accept validation,
    // and D-Bus response serialization for PickerWindow.
    // Ownership: QML-parented when instantiated inside PickerWindow, or C++-parented in tests.
    class CPickerController : public QObject {
        Q_OBJECT

        Q_PROPERTY(QVariantMap request READ request WRITE setRequest NOTIFY requestChanged)
        Q_PROPERTY(bool isSave READ isSave NOTIFY requestChanged)
        Q_PROPERTY(bool isSaveFiles READ isSaveFiles NOTIFY requestChanged)
        Q_PROPERTY(bool directoryMode READ directoryMode NOTIFY requestChanged)
        Q_PROPERTY(bool multiple READ multiple NOTIFY requestChanged)
        Q_PROPERTY(bool modal READ modal NOTIFY requestChanged)
        Q_PROPERTY(QVariantList filters READ filters NOTIFY requestChanged)
        Q_PROPERTY(bool appHasCatchAll READ appHasCatchAll NOTIFY requestChanged)
        Q_PROPERTY(bool useFooterFileType READ useFooterFileType NOTIFY requestChanged)
        Q_PROPERTY(QVariantList filterOptions READ filterOptions NOTIFY requestChanged)
        Q_PROPERTY(QString acceptLabel READ acceptLabel NOTIFY requestChanged)
        Q_PROPERTY(QString windowTitle READ windowTitle NOTIFY requestChanged)
        Q_PROPERTY(int activeFilter READ activeFilter WRITE setActiveFilter NOTIFY activeFilterChanged)
        Q_PROPERTY(QVariantMap choiceValues READ choiceValues NOTIFY choiceValuesChanged)

      public:
        explicit CPickerController(QObject* parent = nullptr);

        [[nodiscard]] QVariantMap request() const {
            return mRequest;
        }
        void                       setRequest(const QVariantMap& request);

        [[nodiscard]] bool         isSave() const;
        [[nodiscard]] bool         isSaveFiles() const;
        [[nodiscard]] bool         directoryMode() const;
        [[nodiscard]] bool         multiple() const;
        [[nodiscard]] bool         modal() const;
        [[nodiscard]] QVariantList filters() const;
        [[nodiscard]] bool         appHasCatchAll() const;
        [[nodiscard]] bool         useFooterFileType() const;
        [[nodiscard]] QVariantList filterOptions() const;
        [[nodiscard]] QString      acceptLabel() const;
        [[nodiscard]] QString      windowTitle() const;

        [[nodiscard]] int          activeFilter() const {
            return mActiveFilter;
        }
        void                      setActiveFilter(int index);

        [[nodiscard]] QVariantMap choiceValues() const {
            return mChoiceValues;
        }

        Q_INVOKABLE void                      initializeFromRequest();
        Q_INVOKABLE void                      setChoiceValue(const QString& choiceId, const QVariant& value);
        [[nodiscard]] Q_INVOKABLE QVariantMap filterAt(int index) const;
        [[nodiscard]] Q_INVOKABLE QString     activeFilterRuleJson() const;
        [[nodiscard]] Q_INVOKABLE QString     updateSaveExtension(const QString& currentName, int previousIndex, int nextIndex) const;
        [[nodiscard]] Q_INVOKABLE QString     resolveStartFolder(const QString& documentsDir) const;
        [[nodiscard]] Q_INVOKABLE QString     buildResponseJson(int code, const QStringList& uris) const;
        [[nodiscard]] Q_INVOKABLE QVariantMap evaluateAccept(const QString& locationKind, const QString& currentPath, const QString& saveName,
                                                             const QStringList& selectedPaths) const;

      Q_SIGNALS:
        void requestChanged();
        void activeFilterChanged();
        void choiceValuesChanged();

      private:
        [[nodiscard]] static QString stripMnemonic(const QString& label);

        QVariantMap                  mRequest;
        int                          mActiveFilter = -1;
        QVariantMap                  mChoiceValues;
    };

} // namespace loaf
