#include "KmtpClient.hpp"

#include "../../utils/StringUtil.hpp"
#include "../../utils/UriUtil.hpp"

#include <algorithm>

namespace loaf {

    std::string CMtpService::hexEncode(std::string_view bytes) {
        return loaf::hexEncode(bytes);
    }

    std::optional<std::string> CMtpService::hexDecode(std::string_view hex) {
        return hex.empty() ? std::nullopt : loaf::hexDecode(hex);
    }

    std::string CMtpService::percentEncode(std::string_view s) {
        return loaf::percentEncode(s);
    }

    std::optional<std::string> CMtpService::percentDecode(std::string_view s) {
        return loaf::percentDecode(s);
    }

    std::optional<SMtpLocation> SMtpLocation::parse(std::string_view input) {
        if (!input.starts_with("mtp://"))
            return std::nullopt;
        std::string_view rest = input.substr(6);
        if (rest.starts_with("loaf/"))
            rest.remove_prefix(5);

        const std::size_t slashCount = static_cast<std::size_t>(std::count(rest.begin(), rest.end(), '/'));
        if (rest.ends_with('/') && slashCount == 1)
            rest.remove_suffix(1);
        if (rest.empty() || rest.find('?') != std::string_view::npos || rest.find('#') != std::string_view::npos)
            return std::nullopt;

        std::vector<std::string_view> parts;
        std::size_t                   start = 0;
        while (start <= rest.size()) {
            std::size_t slash = rest.find('/', start);
            if (slash == std::string_view::npos)
                slash = rest.size();
            parts.push_back(rest.substr(start, slash - start));
            if (slash == rest.size())
                break;
            start = slash + 1;
        }
        if (parts.empty())
            return std::nullopt;

        const std::string_view udiHex = parts[0];
        if (udiHex.empty())
            return std::nullopt;
        for (const char c : udiHex) {
            if (c >= 'A' && c <= 'Z')
                return std::nullopt;
        }
        const auto udi = CMtpService::hexDecode(udiHex);
        if (!udi || !udi->starts_with('/') || udi->find('\0') != std::string::npos)
            return std::nullopt;

        if (parts.size() == 1)
            return SMtpLocation{*udi, std::nullopt, {}};

        const auto storage = CMtpService::percentDecode(parts[1]);
        if (!storage || !isValidPathComponent(*storage))
            return std::nullopt;

        std::vector<std::string> dirs;
        for (std::size_t i = 2; i < parts.size(); ++i) {
            const auto dir = CMtpService::percentDecode(parts[i]);
            if (!dir || !isValidPathComponent(*dir))
                return std::nullopt;
            dirs.push_back(*dir);
        }

        return SMtpLocation{*udi, *storage, std::move(dirs)};
    }

    std::string SMtpLocation::url() const {
        std::string out = "mtp://loaf/" + CMtpService::hexEncode(udi);
        if (storage) {
            out.push_back('/');
            out += CMtpService::percentEncode(*storage);
            for (const std::string& d : dirs) {
                out.push_back('/');
                out += CMtpService::percentEncode(d);
            }
        } else {
            out.push_back('/');
        }
        return out;
    }

    bool SMtpLocation::isRoot() const {
        return !storage.has_value() && dirs.empty();
    }

    std::optional<SMtpLocation> SMtpLocation::parent() const {
        if (!dirs.empty()) {
            auto nextDirs = dirs;
            nextDirs.pop_back();
            return SMtpLocation{udi, storage, std::move(nextDirs)};
        }
        if (storage)
            return SMtpLocation{udi, std::nullopt, {}};
        return std::nullopt;
    }

    std::string SMtpLocation::title() const {
        if (!dirs.empty())
            return dirs.back();
        if (storage)
            return *storage;
        return "Phone";
    }

    std::string SMtpLocation::rootUrl() const {
        return "mtp://loaf/" + CMtpService::hexEncode(udi) + "/";
    }

    std::vector<std::pair<std::string, std::string>> SMtpLocation::breadcrumbs() const {
        std::vector<std::pair<std::string, std::string>> crumbs;
        const std::string                                rootU = rootUrl();
        crumbs.emplace_back("Phone", rootU);
        if (storage) {
            std::string cur = rootU + CMtpService::percentEncode(*storage);
            crumbs.emplace_back(*storage, cur);
            for (const std::string& d : dirs) {
                cur += "/" + CMtpService::percentEncode(d);
                crumbs.emplace_back(d, cur);
            }
        }
        return crumbs;
    }

    std::optional<SMtpLocation> SMtpLocation::child(std::string_view name) const {
        if (!isValidPathComponent(name))
            return std::nullopt;
        if (!storage)
            return SMtpLocation{udi, std::string(name), {}};
        auto nextDirs = dirs;
        nextDirs.emplace_back(name);
        return SMtpLocation{udi, storage, std::move(nextDirs)};
    }

} // namespace loaf
