#pragma once

#include "../network/network_service.hpp"
#include "gui_dispatcher.hpp"

#include "qobject.h"
#include "qstring.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

namespace loaf {

    // Manages saved SMB/WebDAV network profiles, mount/unmount actions, and SMB LAN discovery + ignore list.
    // Ownership: Qt parent-child owned by CLoafCore.
    class CNetworkController : public QObject {
        Q_OBJECT

      public:
        explicit CNetworkController(QObject* parent = nullptr);
        ~CNetworkController() override;

        [[nodiscard]] const std::vector<SNetworkProfile>& profiles() const {
            return mProfiles;
        }
        [[nodiscard]] QString networkProfilesJson() const {
            return mNetworkProfilesJson;
        }
        [[nodiscard]] QString smbProfilesJson() const {
            return mSmbProfilesJson;
        }
        [[nodiscard]] QString smbDiscoveredJson() const {
            return mSmbDiscoveredJson;
        }
        [[nodiscard]] bool smbDiscoveryScanning() const {
            return mSmbDiscoveryScanning;
        }

        void    loadProfiles();
        void    refreshMountStatus();
        QString saveProfile(const QString& id, const QString& protocol, const QString& name, const QString& server, const QString& share, const QString& username,
                            const QString& domain, int port, bool ssl);
        void    removeProfile(const QString& id);
        void    connectProfile(const QString& id, const QString& password, bool remember);
        void    connectProfileWithAuth(const QString& id, const QString& password, bool remember, bool asGuest);
        void    disconnectProfile(const QString& id);
        void    refreshSmbDiscovery();
        void    setSmbDiscoveryEnabled(bool enabled);
        void    addSmbDiscovered(const QString& server, const QString& share);
        void    ignoreSmbServer(const QString& server);
        void    unignoreSmbServer(const QString& server);

      signals:
        void networkProfilesJsonChanged();
        void smbProfilesJsonChanged();
        void smbDiscoveredJsonChanged();
        void smbDiscoveryScanningChanged();
        void placesRefreshNeeded();
        void notify(const QString& kind, const QString& text);
        void passwordRequired(const QString& json);
        void smbMounted(const QString& profileId, const QString& path);

      private:
        void                         connectProfileImpl(const QString& id, std::optional<std::string> password, bool remember, EMountAuthMode mode, bool isExplicitSubmit);
        void                         saveProfiles() const;
        void                         probeMountStatusAsync();

        std::vector<SNetworkProfile> mProfiles;
        QString                      mNetworkProfilesJson  = QStringLiteral("[]");
        QString                      mSmbProfilesJson      = QStringLiteral("[]");
        QString                      mSmbDiscoveredJson    = QStringLiteral("[]");
        bool                         mSmbDiscoveryScanning = false;
        bool                         mSmbDiscoveryEnabled  = true;
        std::shared_ptr<std::atomic<std::uint64_t>> mProbeGeneration;
        CGuiDispatcher                              mDispatcher;
    };

} // namespace loaf
