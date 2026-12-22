#pragma once

#include "qdbusextratypes.h"
#include "qobject.h"
#include "qstring.h"

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace loaf {

    struct SNetworkProfile;

    // Watches org.freedesktop.Secret.Prompt.Completed on the session D-Bus.
    // Ownership: Qt parent-child owned by the active async keyring operation.
    class CSecretPromptWatcher : public QObject {
        Q_OBJECT

      public:
        using TCompletedFn = std::move_only_function<void(bool dismissed, const QDBusVariant& result)>;

        explicit CSecretPromptWatcher(QObject* parent = nullptr);
        ~CSecretPromptWatcher() override;

        [[nodiscard]] bool start(const QString& promptPath, TCompletedFn onCompleted);
        void               cancel();

      private slots:
        void onPromptCompleted(bool dismissed, const QDBusVariant& result);

      private:
        QString      mPromptPath;
        TCompletedFn mOnCompleted;
    };

    class CNetworkKeyring {
      public:
        static constexpr std::string_view               kGvfsSchema = "org.gnome.keyring.NetworkPassword";

        [[nodiscard]] static std::vector<std::string>   keyringAttributes(const SNetworkProfile& profile);
        [[nodiscard]] static std::optional<std::string> lookupPassword(const SNetworkProfile& profile);
        [[nodiscard]] static bool                       storePassword(const SNetworkProfile& profile, std::string_view password);
        static void                                     clearPassword(const SNetworkProfile& profile);

        static void                                     startLookupPassword(const SNetworkProfile& profile, std::move_only_function<void(std::optional<std::string>)> onFinished);
        static void startStorePassword(const SNetworkProfile& profile, std::string_view password, std::move_only_function<void(bool)> onFinished);
    };

} // namespace loaf
