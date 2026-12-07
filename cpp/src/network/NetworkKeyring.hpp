#pragma once

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace loaf {

    struct SNetworkProfile;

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
