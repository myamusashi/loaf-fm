#include "share_controller.hpp"

#include "../graphics/qr_encoder.hpp"
#include "../network/share_service.hpp"
#include "core_helpers.hpp"
#include "util.hpp"

#include "qjsonarray.h"
#include "qjsondocument.h"
#include "qjsonobject.h"
#include "qstandardpaths.h"

#include <vector>

namespace loaf {

    CShareController::CShareController(QObject* parent) : QObject(parent), mDispatcher(this) {
        const auto token = mDispatcher.token();
        runInteractive([this, token]() {
            const bool cloudReady = !QStandardPaths::findExecutable(QStringLiteral("cloudflared")).isEmpty();
            CGuiDispatcher::post(token, [this, cloudReady]() {
                if (mCloudflaredReady != cloudReady) {
                    mCloudflaredReady = cloudReady;
                    emit cloudflaredReadyChanged();
                }
            });
        });
    }

    CShareController::~CShareController() {
        mDispatcher.invalidate();
    }

    void CShareController::startShare(const QString& pathsJson) {
        const auto paths = parseLocalPaths(pathsJson.toStdString());
        if (paths.empty()) {
            emit shareLinkError(QStringLiteral("No files selected to share"));
            return;
        }
        auto*        svc = new CShareService(this);
        SShareConfig cfg;
        cfg.targetPath     = paths.front();
        cfg.useCloudflared = mCloudflaredReady;
        const auto res     = svc->startShare(cfg);
        if (!res.has_value()) {
            svc->deleteLater();
            emit shareLinkError(res.error().toQString());
            return;
        }
        const QString id = QString::number(mNextShareId++);
        mActiveShares.push_back(SActiveShare{id, *res, QString::fromStdString(paths.front().filename().string()), svc});
        QObject::connect(svc, &CShareService::shareUrlChanged, this, [this, id](const QString& newUrl) {
            for (auto& s : mActiveShares) {
                if (s.id == id) {
                    s.url = newUrl;
                    emit shareLinkReady(id, newUrl);
                    break;
                }
            }
        });
        QObject::connect(svc, &CShareService::shareStopped, this, [this, id, svc]() {
            std::erase_if(mActiveShares, [&](const SActiveShare& s) { return s.id == id; });
            svc->deleteLater();
        });
        emit shareLinkReady(id, *res);
    }

    void CShareController::cancelShare(const QString& shareId) {
        for (auto it = mActiveShares.begin(); it != mActiveShares.end(); ++it) {
            if (it->id == shareId) {
                CShareService* svc = it->service;
                mActiveShares.erase(it);
                if (svc != nullptr) {
                    svc->disconnect(this);
                    svc->stopShare();
                    svc->deleteLater();
                }
                return;
            }
        }
    }

    QString CShareController::listSharesJson() const {
        QJsonArray arr;
        for (const auto& s : mActiveShares) {
            QJsonObject o;
            o.insert(QStringLiteral("id"), s.id);
            o.insert(QStringLiteral("name"), s.name);
            o.insert(QStringLiteral("url"), s.url);
            arr.append(o);
        }
        return QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact));
    }

    QString CShareController::shareLinksJson(const QString& shareId) const {
        auto makeEntry = [](const QString& kind, const QString& label, const QString& url) {
            const SQrMatrix qr = CQrEncoder::encode(url.toStdString());
            QJsonObject     qrObj;
            qrObj.insert(QStringLiteral("size"), qr.size);
            qrObj.insert(QStringLiteral("bits"), QString::fromStdString(qr.bits));
            QJsonObject o;
            o.insert(QStringLiteral("kind"), kind);
            o.insert(QStringLiteral("label"), label);
            o.insert(QStringLiteral("url"), url);
            o.insert(QStringLiteral("qr"), qrObj);
            return o;
        };
        QJsonArray arr;
        for (const auto& s : mActiveShares) {
            if (s.id != shareId)
                continue;
            const QString tunnelUrl = s.service != nullptr ? s.service->tunnelUrl() : QString{};
            const QString lanUrl    = s.service != nullptr ? s.service->lanUrl() : s.url;
            if (!tunnelUrl.isEmpty())
                arr.append(makeEntry(QStringLiteral("public"), QStringLiteral("Public Link"), tunnelUrl));
            if (!lanUrl.isEmpty())
                arr.append(makeEntry(QStringLiteral("lan"), QStringLiteral("Local Network"), lanUrl));
        }
        return QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact));
    }

    bool CShareController::isCloudflaredInstalled() const {
        return !QStandardPaths::findExecutable(QStringLiteral("cloudflared")).isEmpty();
    }

    void CShareController::installCloudflared() {
        emit notify(QStringLiteral("info"), QStringLiteral("Install cloudflared from your system package manager"));
    }

} // namespace loaf
