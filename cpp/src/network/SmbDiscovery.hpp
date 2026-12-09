#pragma once

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace loaf {

    struct SDiscoveredServer {
        std::string              server;
        std::string              name;
        std::string              address;
        std::vector<std::string> shares;
        std::string              source;
    };

    class CSmbDiscovery {
      public:
        static void                                          addAvahiRecord(std::string_view name, std::string_view service, std::string_view host, std::string_view address,
                                                                            std::map<std::string, SDiscoveredServer>& found);
        static void                                          parseNmblookup(std::string_view output, std::map<std::string, SDiscoveredServer>& found);
        static void                                          parseGioNetwork(std::string_view output, std::map<std::string, SDiscoveredServer>& found);
        [[nodiscard]] static std::vector<std::string>        parseSmbclientShares(std::string_view output);
        [[nodiscard]] static std::optional<std::string_view> xmlTagText(std::string_view xml, std::string_view tag);
        [[nodiscard]] static std::optional<std::string>      hostFromUrl(std::string_view url);
        static void                                          parseWsDiscoveryResponse(std::string_view xml, std::map<std::string, SDiscoveredServer>& found);

        [[nodiscard]] static std::vector<SDiscoveredServer>  discoverSmbServers();
        static void                                          startDiscoverSmbServers(std::move_only_function<void(std::vector<SDiscoveredServer>)> onFinished);
    };

} // namespace loaf
