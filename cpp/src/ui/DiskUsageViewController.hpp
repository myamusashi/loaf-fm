#pragma once

#include "qobject.h"
#include "qpointer.h"
#include "qstring.h"
#include "qvariant.h"

namespace loaf {

    class CLoafCore;

    // UI state controller for DiskUsageView inside Properties > Storage.
    // Owns parsed scan progress, focus metadata, rings, entries, and breadcrumbs
    // so QML remains purely declarative and state survives lazy tab loading.
    // Ownership: QML-parented inside PropertiesDialog, or C++-parented in tests.
    class CDiskUsageViewController : public QObject {
        Q_OBJECT

        Q_PROPERTY(QObject* coreBackend READ coreBackend WRITE setCoreBackend NOTIFY coreBackendChanged)
        Q_PROPERTY(int activeScanId READ activeScanId NOTIFY stateChanged)
        Q_PROPERTY(bool scanning READ scanning NOTIFY stateChanged)
        Q_PROPERTY(bool cancelled READ cancelled NOTIFY stateChanged)
        Q_PROPERTY(bool hasResult READ hasResult NOTIFY focusChanged)
        Q_PROPERTY(bool isFailed READ isFailed NOTIFY focusChanged)
        Q_PROPERTY(bool isPartial READ isPartial NOTIFY focusChanged)
        Q_PROPERTY(QVariantMap progressInfo READ progressInfo NOTIFY progressChanged)
        Q_PROPERTY(bool hasProgress READ hasProgress NOTIFY progressChanged)
        Q_PROPERTY(QVariantMap focusData READ focusData NOTIFY focusChanged)
        Q_PROPERTY(QVariantList rings READ rings NOTIFY focusChanged)
        Q_PROPERTY(QVariantList entries READ entries NOTIFY focusChanged)
        Q_PROPERTY(QVariantList breadcrumbs READ breadcrumbs NOTIFY focusChanged)

      public:
        explicit CDiskUsageViewController(QObject* parent = nullptr);
        ~CDiskUsageViewController() override;

        [[nodiscard]] QObject* coreBackend() const;
        void                   setCoreBackend(QObject* backend);

        [[nodiscard]] int      activeScanId() const {
            return mActiveScanId;
        }
        [[nodiscard]] bool scanning() const {
            return mScanning;
        }
        [[nodiscard]] bool cancelled() const {
            return mCancelled;
        }
        [[nodiscard]] bool hasResult() const {
            return mHasResult;
        }
        [[nodiscard]] bool isFailed() const {
            return mHasResult && mStatus == QLatin1StringView("failed");
        }
        [[nodiscard]] bool isPartial() const {
            return mHasResult && mStatus == QLatin1StringView("partial");
        }
        [[nodiscard]] QVariantMap progressInfo() const {
            return mProgressInfo;
        }
        [[nodiscard]] bool hasProgress() const {
            return mHasProgress;
        }
        [[nodiscard]] QVariantMap focusData() const {
            return mFocusData;
        }
        [[nodiscard]] QVariantList rings() const {
            return mRings;
        }
        [[nodiscard]] QVariantList entries() const {
            return mEntries;
        }
        [[nodiscard]] QVariantList breadcrumbs() const {
            return mBreadcrumbs;
        }

        Q_INVOKABLE void startScan(const QString& path);
        Q_INVOKABLE void cancelIfRunning();
        Q_INVOKABLE void reset();
        Q_INVOKABLE void focusNode(int nodeId);
        Q_INVOKABLE void goBack();

      Q_SIGNALS:
        void coreBackendChanged();
        void stateChanged();
        void progressChanged();
        void focusChanged();
        void focusActivated();

      private:
        void                onDiskUsageProgress(int scanId, const QString& infoJson);
        void                onDiskUsageReady(int scanId, const QString& focusJson);
        bool                applyFocusJson(const QString& focusJson);
        void                clearFocus();

        QPointer<CLoafCore> mCore;
        int                 mActiveScanId = 0;
        bool                mScanning     = false;
        bool                mCancelled    = false;
        bool                mHasProgress  = false;
        bool                mHasResult    = false;
        QString             mStatus;
        QVariantMap         mProgressInfo;
        QVariantMap         mFocusData;
        QVariantList        mRings;
        QVariantList        mEntries;
        QVariantList        mBreadcrumbs;
    };

} // namespace loaf
