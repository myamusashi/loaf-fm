#include "DiskUsageViewController.hpp"

#include "../core/LoafCore.hpp"

#include "qjsondocument.h"
#include "qjsonobject.h"

namespace loaf {

    CDiskUsageViewController::CDiskUsageViewController(QObject* parent) : QObject(parent) {}

    CDiskUsageViewController::~CDiskUsageViewController() {
        cancelIfRunning();
    }

    QObject* CDiskUsageViewController::coreBackend() const {
        return mCore.data();
    }

    void CDiskUsageViewController::setCoreBackend(QObject* backend) {
        auto* nextCore = qobject_cast<CLoafCore*>(backend);
        if (mCore.data() == nextCore)
            return;
        if (mCore) {
            disconnect(mCore.data(), &CLoafCore::disk_usage_progress, this, &CDiskUsageViewController::onDiskUsageProgress);
            disconnect(mCore.data(), &CLoafCore::disk_usage_ready, this, &CDiskUsageViewController::onDiskUsageReady);
        }
        mCore = nextCore;
        if (mCore) {
            connect(mCore.data(), &CLoafCore::disk_usage_progress, this, &CDiskUsageViewController::onDiskUsageProgress);
            connect(mCore.data(), &CLoafCore::disk_usage_ready, this, &CDiskUsageViewController::onDiskUsageReady);
        }
        Q_EMIT coreBackendChanged();
    }

    void CDiskUsageViewController::startScan(const QString& path) {
        if (!mCore || path.isEmpty())
            return;
        mScanning    = true;
        mCancelled   = false;
        mHasProgress = false;
        mProgressInfo.clear();
        clearFocus();
        mActiveScanId = mCore->start_disk_usage(path);
        Q_EMIT stateChanged();
        Q_EMIT progressChanged();
        Q_EMIT focusChanged();
    }

    void CDiskUsageViewController::cancelIfRunning() {
        if (!mScanning)
            return;
        mScanning     = false;
        mCancelled    = true;
        mActiveScanId = 0;
        if (mCore)
            mCore->cancel_disk_usage();
        Q_EMIT stateChanged();
    }

    void CDiskUsageViewController::reset() {
        if ((mScanning || mActiveScanId > 0) && mCore)
            mCore->cancel_disk_usage();
        mActiveScanId = 0;
        mScanning     = false;
        mCancelled    = false;
        mHasProgress  = false;
        mProgressInfo.clear();
        clearFocus();
        Q_EMIT stateChanged();
        Q_EMIT progressChanged();
        Q_EMIT focusChanged();
    }

    void CDiskUsageViewController::focusNode(int nodeId) {
        if (!mCore || mActiveScanId <= 0 || nodeId < 0)
            return;
        const QString raw = mCore->focus_disk_usage(mActiveScanId, nodeId);
        if (applyFocusJson(raw)) {
            Q_EMIT focusChanged();
            Q_EMIT focusActivated();
        }
    }

    void CDiskUsageViewController::goBack() {
        if (mBreadcrumbs.size() <= 1)
            return;
        const QVariantMap parentCrumb = mBreadcrumbs.at(mBreadcrumbs.size() - 2).toMap();
        bool              ok          = false;
        const int         nodeId      = parentCrumb.value(QStringLiteral("node_id")).toInt(&ok);
        if (ok && nodeId >= 0)
            focusNode(nodeId);
    }

    void CDiskUsageViewController::onDiskUsageProgress(int scanId, const QString& infoJson) {
        if (!mScanning || scanId != mActiveScanId)
            return;
        const QJsonDocument doc = QJsonDocument::fromJson(infoJson.toUtf8());
        if (!doc.isObject())
            return;
        mProgressInfo = doc.object().toVariantMap();
        mHasProgress  = true;
        Q_EMIT progressChanged();
    }

    void CDiskUsageViewController::onDiskUsageReady(int scanId, const QString& focusJson) {
        if (scanId != mActiveScanId)
            return;
        mScanning  = false;
        mCancelled = false;
        if (!applyFocusJson(focusJson))
            clearFocus();
        Q_EMIT stateChanged();
        Q_EMIT focusChanged();
        if (mHasResult && !isFailed())
            Q_EMIT focusActivated();
    }

    bool CDiskUsageViewController::applyFocusJson(const QString& focusJson) {
        const QJsonDocument doc = QJsonDocument::fromJson(focusJson.toUtf8());
        if (!doc.isObject())
            return false;
        const QVariantMap parsed = doc.object().toVariantMap();
        if (!parsed.value(QStringLiteral("valid")).toBool())
            return false;
        mFocusData   = parsed;
        mHasResult   = true;
        mStatus      = parsed.value(QStringLiteral("status")).toString();
        mRings       = parsed.value(QStringLiteral("rings")).toList();
        mEntries     = parsed.value(QStringLiteral("entries")).toList();
        mBreadcrumbs = parsed.value(QStringLiteral("breadcrumbs")).toList();
        return true;
    }

    void CDiskUsageViewController::clearFocus() {
        mHasResult = false;
        mStatus.clear();
        mFocusData.clear();
        mRings.clear();
        mEntries.clear();
        mBreadcrumbs.clear();
    }

} // namespace loaf
