#pragma once

#include "../utils/GuiDispatcher.hpp"

#include "qobject.h"
#include "qstring.h"

#include <cstdint>
#include <vector>

namespace loaf {

    class CShareService;

    // Manages active peer-to-peer HTTP/cloudflared shares and QR link serialization.
    // Ownership: Qt parent-child owned by CLoafCore.
    class CShareController : public QObject {
        Q_OBJECT

      public:
        explicit CShareController(QObject* parent = nullptr);
        ~CShareController() override;

        [[nodiscard]] bool cloudflaredReady() const {
            return mCloudflaredReady;
        }

        void                  startShare(const QString& pathsJson);
        void                  cancelShare(const QString& shareId);
        [[nodiscard]] QString listSharesJson() const;
        [[nodiscard]] QString shareLinksJson(const QString& shareId) const;
        [[nodiscard]] bool    isCloudflaredInstalled() const;
        void                  installCloudflared();

      signals:
        void cloudflaredReadyChanged();
        void shareLinkReady(const QString& shareId, const QString& url);
        void shareLinkError(const QString& message);
        void notify(const QString& kind, const QString& text);

      private:
        struct SActiveShare {
            QString        id;
            QString        url;
            QString        name;
            CShareService* service = nullptr;
        };

        std::vector<SActiveShare> mActiveShares;
        std::uint64_t             mNextShareId      = 1;
        bool                      mCloudflaredReady = false;
        CGuiDispatcher            mDispatcher;
    };

} // namespace loaf
