#include "IconResolver.hpp"

#include "../core/MountUriUtil.hpp"
#include "../core/Util.hpp"

#include "qcoreapplication.h"
#include "qdbusconnection.h"
#include "qdbusextratypes.h"
#include "qdbusmessage.h"
#include "qguiapplication.h"
#include "qicon.h"
#include "qstring.h"
#include "qthread.h"
#include "qvariant.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <flat_map>
#include <fstream>
#include <functional>
#include <list>
#include <memory>
#include <mutex>
#include <set>
#include <shared_mutex>
#include <string_view>
#include <sys/stat.h>
#include <unordered_map>
#include <unordered_set>

namespace loaf {
    namespace {

        constexpr std::array<std::string_view, 3> kExtensions = {"svg", "png", "xpm"};

        [[nodiscard]] constexpr bool              isAsciiSpace(unsigned char c) noexcept {
            return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f';
        }

        [[nodiscard]] constexpr unsigned char toAsciiLowerByte(unsigned char c) noexcept {
            return (c >= 'A' && c <= 'Z') ? static_cast<unsigned char>(c + ('a' - 'A')) : c;
        }

        [[nodiscard]] constexpr std::string_view trimView(std::string_view sv) noexcept {
            while (!sv.empty() && isAsciiSpace(static_cast<unsigned char>(sv.front())))
                sv.remove_prefix(1);
            while (!sv.empty() && isAsciiSpace(static_cast<unsigned char>(sv.back())))
                sv.remove_suffix(1);
            return sv;
        }

        [[nodiscard]] bool asciiLessIgnoreCase(std::string_view a, std::string_view b) noexcept {
            const std::size_t n = std::min(a.size(), b.size());
            for (std::size_t i = 0; i < n; ++i) {
                const unsigned char ca = toAsciiLowerByte(static_cast<unsigned char>(a[i]));
                const unsigned char cb = toAsciiLowerByte(static_cast<unsigned char>(b[i]));
                if (ca != cb)
                    return ca < cb;
            }
            return a.size() < b.size();
        }

        template <typename Fn>
        void forEachLine(std::string_view content, Fn&& fn) {
            std::size_t pos = 0;
            while (pos < content.size()) {
                const std::size_t nl  = content.find('\n', pos);
                const std::size_t end = (nl == std::string_view::npos) ? content.size() : nl;
                if (!fn(content.substr(pos, end - pos)))
                    break;
                if (nl == std::string_view::npos)
                    break;
                pos = nl + 1;
            }
        }

        std::optional<std::string> readTextFile(const std::filesystem::path& path) {
            std::ifstream in(path, std::ios::binary | std::ios::ate);
            if (!in.is_open())
                return std::nullopt;
            const auto endPos = in.tellg();
            if (endPos < 0)
                return std::nullopt;
            std::string out(static_cast<std::size_t>(endPos), '\0');
            in.seekg(0, std::ios::beg);
            if (!out.empty() && !in.read(out.data(), static_cast<std::streamsize>(out.size())))
                return std::nullopt;
            return out;
        }

        std::optional<std::string> iniValue(const std::filesystem::path& path, std::string_view group, std::string_view key) {
            const auto content = readTextFile(path);
            if (!content)
                return std::nullopt;
            bool                       inGroup = false;
            std::optional<std::string> found;
            forEachLine(*content, [&](std::string_view line) {
                const std::string_view trimmed = trimView(line);
                if (trimmed.starts_with('[')) {
                    inGroup = (trimmed == group);
                    return true;
                }
                if (!inGroup)
                    return true;
                const std::size_t eq = trimmed.find('=');
                if (eq == std::string_view::npos)
                    return true;
                if (trimView(trimmed.substr(0, eq)) == key) {
                    std::string_view val = trimView(trimmed.substr(eq + 1));
                    if (val.size() >= 2 && val.front() == '"' && val.back() == '"')
                        val = val.substr(1, val.size() - 2);
                    if (!val.empty()) {
                        found = std::string(val);
                        return false;
                    }
                }
                return true;
            });
            return found;
        }

        struct SThemeHeaderInfo {
            bool        hasDirectories = false;
            bool        hidden         = false;
            std::string displayName;
        };

        std::optional<SThemeHeaderInfo> readThemeHeader(const std::filesystem::path& indexPath) {
            const auto content = readTextFile(indexPath);
            if (!content)
                return std::nullopt;
            SThemeHeaderInfo info;
            bool             inGroup   = false;
            bool             seenGroup = false;
            forEachLine(*content, [&](std::string_view line) {
                const std::string_view trimmed = trimView(line);
                if (trimmed.empty() || trimmed.starts_with('#'))
                    return true;
                if (trimmed.starts_with('[')) {
                    if (seenGroup)
                        return false;
                    inGroup = (trimmed == "[Icon Theme]");
                    if (inGroup)
                        seenGroup = true;
                    return true;
                }
                if (!inGroup)
                    return true;
                const std::size_t eq = trimmed.find('=');
                if (eq == std::string_view::npos)
                    return true;
                const std::string_view k = trimView(trimmed.substr(0, eq));
                std::string_view       v = trimView(trimmed.substr(eq + 1));
                if (v.size() >= 2 && v.front() == '"' && v.back() == '"')
                    v = v.substr(1, v.size() - 2);
                if (v.empty())
                    return true;
                if (k == "Directories")
                    info.hasDirectories = true;
                else if (k == "Hidden")
                    info.hidden = (v == "true");
                else if (k == "Name" && info.displayName.empty())
                    info.displayName = std::string(v);
                return true;
            });
            return info;
        }

        struct SIconCacheKey {
            std::string   theme;
            std::string   name;
            std::uint32_t size = 0;

            bool          operator==(const SIconCacheKey&) const = default;
        };

        struct SIconCacheKeyView {
            std::string_view theme;
            std::string_view name;
            std::uint32_t    size = 0;
        };

        struct SIconCacheKeyHash {
            using is_transparent = void;

            static std::size_t mix(std::string_view theme, std::string_view name, std::uint32_t size) noexcept {
                std::size_t h = std::hash<std::string_view>{}(theme);
                h ^= std::hash<std::string_view>{}(name) + 0x9e3779b97f4a7c15ULL + (h << 6U) + (h >> 2U);
                h ^= std::hash<std::uint32_t>{}(size) + 0x9e3779b97f4a7c15ULL + (h << 6U) + (h >> 2U);
                return h;
            }

            std::size_t operator()(const SIconCacheKey& key) const noexcept {
                return mix(key.theme, key.name, key.size);
            }
            std::size_t operator()(const SIconCacheKeyView& key) const noexcept {
                return mix(key.theme, key.name, key.size);
            }
        };

        struct SIconCacheKeyEq {
            using is_transparent = void;

            bool operator()(const SIconCacheKey& a, const SIconCacheKey& b) const noexcept {
                return a.size == b.size && a.name == b.name && a.theme == b.theme;
            }
            bool operator()(const SIconCacheKey& a, const SIconCacheKeyView& b) const noexcept {
                return a.size == b.size && a.name == b.name && a.theme == b.theme;
            }
            bool operator()(const SIconCacheKeyView& a, const SIconCacheKey& b) const noexcept {
                return a.size == b.size && a.name == b.name && a.theme == b.theme;
            }
        };

        constexpr std::size_t                                                                            kMaxIconCacheEntries = 2048;

        std::shared_mutex                                                                                gThemesMutex;
        std::unordered_map<std::string, std::shared_ptr<const SIconTheme>, SStringHash, std::equal_to<>> gThemesCache;

        using TIconLruList = std::list<std::pair<SIconCacheKey, std::string>>;
        std::mutex                                                                                    gIconCacheMutex;
        TIconLruList                                                                                  gIconCacheLru;
        std::unordered_map<SIconCacheKey, TIconLruList::iterator, SIconCacheKeyHash, SIconCacheKeyEq> gIconCacheIndex;

        std::mutex                                                                                    gSystemThemeMutex;
        std::optional<std::string>                                                                    gSystemTheme;

        [[nodiscard]] bool                                                                            isRegularFilePath(const char* cPath) noexcept {
            struct stat st{};
            return ::stat(cPath, &st) == 0 && S_ISREG(st.st_mode);
        }

        std::shared_ptr<const SIconTheme> loadThemeShared(std::string_view name) {
            {
                std::shared_lock lock(gThemesMutex);
                if (const auto it = gThemesCache.find(name); it != gThemesCache.end())
                    return it->second;
            }

            SIconTheme      theme;
            bool            parsed = false;
            std::error_code ec;
            for (const auto& base : CIconResolver::baseDirs()) {
                const auto root = base / name;
                if (!std::filesystem::is_directory(root, ec) || ec)
                    continue;
                theme.roots.push_back(root);
                if (!parsed) {
                    if (const auto content = readTextFile(root / "index.theme")) {
                        auto [dirs, inherits] = CIconResolver::parseIndex(*content);
                        theme.dirs            = std::move(dirs);
                        theme.inherits        = std::move(inherits);
                        parsed                = true;
                    }
                }
            }

            std::shared_ptr<const SIconTheme> result;
            if (parsed)
                result = std::make_shared<const SIconTheme>(std::move(theme));

            std::unique_lock lock(gThemesMutex);
            gThemesCache[std::string(name)] = result;
            return result;
        }

        std::optional<std::filesystem::path> lookupIn(const SIconTheme& theme, std::string_view name, std::uint32_t size) {
            std::array<std::string, 3> fileNames;
            for (std::size_t i = 0; i < kExtensions.size(); ++i) {
                fileNames[i].reserve(name.size() + 1 + kExtensions[i].size());
                fileNames[i].append(name);
                fileNames[i].push_back('.');
                fileNames[i].append(kExtensions[i]);
            }

            std::string pathBuf;
            pathBuf.reserve(256);

            auto probe = [&](const std::string& rootStr, std::string_view subDir, const std::string& fileName) -> bool {
                pathBuf.clear();
                pathBuf.append(rootStr);
                if (!pathBuf.empty() && pathBuf.back() != '/')
                    pathBuf.push_back('/');
                pathBuf.append(subDir);
                if (!subDir.empty() && subDir.back() != '/')
                    pathBuf.push_back('/');
                pathBuf.append(fileName);
                return isRegularFilePath(pathBuf.c_str());
            };

            std::vector<std::string> rootStrs;
            rootStrs.reserve(theme.roots.size());
            for (const auto& root : theme.roots)
                rootStrs.push_back(root.native());

            for (const SIconSubDir& dir : theme.dirs) {
                if (!CIconResolver::matchesSize(dir, size))
                    continue;
                for (const std::string& rootStr : rootStrs) {
                    for (const std::string& fileName : fileNames) {
                        if (probe(rootStr, dir.path, fileName))
                            return std::filesystem::path(pathBuf);
                    }
                }
            }

            std::optional<std::pair<std::uint32_t, std::filesystem::path>> best;
            for (const SIconSubDir& dir : theme.dirs) {
                const std::uint32_t dist = CIconResolver::sizeDistance(dir, size);
                if (best && dist >= best->first)
                    continue;
                bool matchedDir = false;
                for (const std::string& rootStr : rootStrs) {
                    for (const std::string& fileName : fileNames) {
                        if (probe(rootStr, dir.path, fileName)) {
                            best       = std::make_pair(dist, std::filesystem::path(pathBuf));
                            matchedDir = true;
                            break;
                        }
                    }
                    if (matchedDir)
                        break;
                }
            }
            if (best)
                return best->second;
            return std::nullopt;
        }

        std::optional<std::filesystem::path> lookupChain(std::string_view themeName, std::string_view name, std::uint32_t size, std::size_t depth,
                                                         std::vector<std::string>& visited) {
            if (depth > 8 || std::ranges::find(visited, themeName) != visited.end())
                return std::nullopt;
            visited.emplace_back(themeName);
            const auto theme = loadThemeShared(themeName);
            if (!theme)
                return std::nullopt;
            if (const auto path = lookupIn(*theme, name, size))
                return path;
            for (const std::string& parent : theme->inherits) {
                if (const auto path = lookupChain(parent, name, size, depth + 1, visited))
                    return path;
            }
            return std::nullopt;
        }

        std::optional<std::string> portalIconTheme() {
            QDBusConnection bus = QDBusConnection::sessionBus();
            if (!bus.isConnected())
                return std::nullopt;
            QDBusMessage call = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.portal.Desktop"), QStringLiteral("/org/freedesktop/portal/desktop"),
                                                               QStringLiteral("org.freedesktop.portal.Settings"), QStringLiteral("Read"));
            call << QStringLiteral("org.gnome.desktop.interface") << QStringLiteral("icon-theme");
            const QDBusMessage reply = bus.call(call, QDBus::Block, 500);
            if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty())
                return std::nullopt;
            QVariant outer = reply.arguments().constFirst();
            if (outer.canConvert<QDBusVariant>())
                outer = outer.value<QDBusVariant>().variant();
            if (outer.canConvert<QDBusVariant>())
                outer = outer.value<QDBusVariant>().variant();
            const std::string val = trimCopy(outer.toString().toStdString());
            if (val.empty())
                return std::nullopt;
            return val;
        }

        std::optional<std::string> qtIconTheme(std::string_view hint) {
            std::string val = trimCopy(hint);
            if (val.empty()) {
                auto* app = qobject_cast<QGuiApplication*>(QCoreApplication::instance());
                if (app != nullptr && QThread::currentThread() == app->thread())
                    val = trimCopy(QIcon::themeName().toStdString());
            }
            if (val.empty() || val == "hicolor")
                return std::nullopt;
            return val;
        }

        std::string detectSystemTheme(std::string_view qtThemeHint, const std::optional<std::string>& prefetchedPortal, bool allowPortalDbus) {
            if (const char* envTheme = std::getenv("LOAF_ICON_THEME"); envTheme != nullptr && envTheme[0] != '\0')
                return envTheme;

            const auto  cfg = configHome();
            std::string desktop;
            if (const char* envDesk = std::getenv("XDG_CURRENT_DESKTOP"); envDesk != nullptr) {
                desktop = envDesk;
                for (char& c : desktop)
                    c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            }

            const auto kde = [&]() { return iniValue(cfg / "kdeglobals", "[Icons]", "Theme"); };
            const auto gtk = [&]() {
                auto v = iniValue(cfg / "gtk-4.0/settings.ini", "[Settings]", "gtk-icon-theme-name");
                if (!v)
                    v = iniValue(cfg / "gtk-3.0/settings.ini", "[Settings]", "gtk-icon-theme-name");
                return v;
            };
            const auto portal = [&]() -> std::optional<std::string> {
                if (prefetchedPortal.has_value())
                    return prefetchedPortal;
                return allowPortalDbus ? portalIconTheme() : std::nullopt;
            };

            std::optional<std::string> picked;
            if (desktop.find("KDE") != std::string::npos) {
                picked = kde();
                if (!picked)
                    picked = qtIconTheme(qtThemeHint);
                if (!picked)
                    picked = portal();
                if (!picked)
                    picked = gtk();
            } else {
                picked = portal();
                if (!picked)
                    picked = qtIconTheme(qtThemeHint);
                if (!picked)
                    picked = gtk();
                if (!picked)
                    picked = kde();
            }

            if (picked && loadThemeShared(*picked))
                return *picked;
            if (loadThemeShared("Adwaita"))
                return "Adwaita";
            return "hicolor";
        }

    } // namespace

    std::vector<std::filesystem::path> CIconResolver::baseDirs() {
        std::vector<std::filesystem::path> dirs;
        dirs.push_back(homeDir() / ".icons");
        dirs.push_back(dataHome() / "icons");
        for (const auto& d : dataDirs())
            dirs.push_back(d / "icons");
        dirs.emplace_back("/usr/share/pixmaps");

        std::vector<std::filesystem::path> deduped;
        deduped.reserve(dirs.size());
        for (auto& d : dirs) {
            if (deduped.empty() || deduped.back() != d)
                deduped.push_back(std::move(d));
        }
        return deduped;
    }

    std::pair<std::vector<SIconSubDir>, std::vector<std::string>> CIconResolver::parseIndex(std::string_view content) {
        using TSectionMap = std::flat_map<std::string_view, std::string_view>;
        std::unordered_map<std::string_view, TSectionMap> sections;
        std::string_view                                  current;
        TSectionMap*                                      currentSec = nullptr;

        forEachLine(content, [&](std::string_view line) {
            const std::string_view trimmed = trimView(line);
            if (trimmed.empty() || trimmed.starts_with('#'))
                return true;
            if (trimmed.starts_with('[') && trimmed.ends_with(']') && trimmed.size() >= 2) {
                current    = trimmed.substr(1, trimmed.size() - 2);
                currentSec = &sections[current];
                return true;
            }
            const std::size_t eq = trimmed.find('=');
            if (eq != std::string_view::npos) {
                if (currentSec == nullptr)
                    currentSec = &sections[current];
                (*currentSec)[trimView(trimmed.substr(0, eq))] = trimView(trimmed.substr(eq + 1));
            }
            return true;
        });

        const auto mainIt = sections.find("Icon Theme");
        const auto listOf = [&](std::string_view key) {
            std::vector<std::string_view> out;
            if (mainIt == sections.end())
                return out;
            const auto kv = mainIt->second.find(key);
            if (kv == mainIt->second.end())
                return out;
            const std::string_view raw = kv->second;
            std::size_t            pos = 0;
            while (pos < raw.size()) {
                const std::size_t      comma = raw.find(',', pos);
                const std::size_t      end   = (comma == std::string_view::npos) ? raw.size() : comma;
                const std::string_view t     = trimView(raw.substr(pos, end - pos));
                if (!t.empty())
                    out.push_back(t);
                if (comma == std::string_view::npos)
                    break;
                pos = comma + 1;
            }
            return out;
        };

        std::vector<std::string_view> names  = listOf("Directories");
        const auto                    scaled = listOf("ScaledDirectories");
        names.insert(names.end(), scaled.begin(), scaled.end());

        std::vector<SIconSubDir> dirs;
        dirs.reserve(names.size());
        for (const std::string_view name : names) {
            const auto secIt = sections.find(name);
            if (secIt == sections.end())
                continue;
            const auto& sec = secIt->second;
            const auto  num = [&](std::string_view key, std::uint32_t fallback) -> std::uint32_t {
                const auto it = sec.find(key);
                if (it == sec.end())
                    return fallback;
                std::uint32_t val    = 0;
                const auto [ptr, ec] = std::from_chars(it->second.data(), it->second.data() + it->second.size(), val);
                return (ec == std::errc{} && ptr == it->second.data() + it->second.size()) ? val : fallback;
            };
            const std::uint32_t size = num("Size", 48);
            EIconDirType        kind = EIconDirType::Threshold;
            if (const auto typeIt = sec.find("Type"); typeIt != sec.end()) {
                if (typeIt->second == "Fixed")
                    kind = EIconDirType::Fixed;
                else if (typeIt->second == "Scalable")
                    kind = EIconDirType::Scalable;
            }
            dirs.push_back(SIconSubDir{
                .path      = std::string(name),
                .size      = size,
                .minSize   = num("MinSize", size),
                .maxSize   = num("MaxSize", size),
                .threshold = num("Threshold", 2),
                .kind      = kind,
                .scale     = num("Scale", 1),
            });
        }

        const auto               inheritViews = listOf("Inherits");
        std::vector<std::string> inherits;
        inherits.reserve(inheritViews.size());
        for (const std::string_view inh : inheritViews)
            inherits.emplace_back(inh);
        return {std::move(dirs), std::move(inherits)};
    }

    bool CIconResolver::matchesSize(const SIconSubDir& dir, std::uint32_t size) {
        if (dir.scale != 1)
            return false;
        if (dir.kind == EIconDirType::Fixed)
            return dir.size == size;
        if (dir.kind == EIconDirType::Scalable)
            return dir.minSize <= size && size <= dir.maxSize;
        const std::uint32_t low = dir.size > dir.threshold ? dir.size - dir.threshold : 0;
        return low <= size && size <= dir.size + dir.threshold;
    }

    std::uint32_t CIconResolver::sizeDistance(const SIconSubDir& dir, std::uint32_t size) {
        if (dir.kind == EIconDirType::Scalable) {
            if (size < dir.minSize)
                return dir.minSize - size;
            if (size > dir.maxSize)
                return size - dir.maxSize;
            return 0;
        }
        if (dir.kind == EIconDirType::Threshold) {
            if (size + dir.threshold < dir.size)
                return dir.size - dir.threshold - size;
            if (size > dir.size + dir.threshold)
                return size - dir.size - dir.threshold;
            return 0;
        }
        return dir.size > size ? dir.size - size : size - dir.size;
    }

    std::optional<SIconTheme> CIconResolver::loadTheme(std::string_view name) {
        if (const auto ptr = loadThemeShared(name))
            return *ptr;
        return std::nullopt;
    }

    std::vector<std::string> CIconResolver::fallbackNames(std::string_view name) {
        std::vector<std::string> out;
        bool                     symbolic = false;
        std::string              current(name);
        if (current.ends_with("-symbolic")) {
            current.resize(current.size() - 9);
            symbolic = true;
        }
        while (true) {
            if (symbolic) {
                out.push_back(current + "-symbolic");
                out.push_back(current);
            } else {
                out.push_back(current);
                out.push_back(current + "-symbolic");
            }
            const std::size_t dash = current.rfind('-');
            if (dash == std::string::npos || dash == 0)
                break;
            current.resize(dash);
        }
        return out;
    }

    std::string CIconResolver::resolve(std::string_view theme, std::string_view name, std::uint32_t size) {
        if (name.empty())
            return {};
        const SIconCacheKeyView keyView{theme, name, size};
        {
            std::scoped_lock lock(gIconCacheMutex);
            if (const auto it = gIconCacheIndex.find(keyView); it != gIconCacheIndex.end()) {
                gIconCacheLru.splice(gIconCacheLru.begin(), gIconCacheLru, it->second);
                return it->second->second;
            }
        }

        std::optional<std::filesystem::path> found;
        std::string                          pixmapBuf;
        pixmapBuf.reserve(64);
        for (const std::string& candidate : fallbackNames(name)) {
            std::vector<std::string> visited;
            visited.reserve(8);
            for (const std::string_view targetTheme : {theme, std::string_view("hicolor")}) {
                if (const auto p = lookupChain(targetTheme, candidate, size, 0, visited)) {
                    found = p;
                    break;
                }
            }
            if (found)
                break;
            for (const std::string_view ext : kExtensions) {
                pixmapBuf.assign("/usr/share/pixmaps/");
                pixmapBuf.append(candidate);
                pixmapBuf.push_back('.');
                pixmapBuf.append(ext);
                if (isRegularFilePath(pixmapBuf.c_str())) {
                    found = std::filesystem::path(pixmapBuf);
                    break;
                }
            }
            if (found)
                break;
        }

        const std::string url = found ? ("file://" + encodeFilePath(*found)) : std::string{};
        std::scoped_lock  lock(gIconCacheMutex);
        if (const auto it = gIconCacheIndex.find(keyView); it != gIconCacheIndex.end()) {
            it->second->second = url;
            gIconCacheLru.splice(gIconCacheLru.begin(), gIconCacheLru, it->second);
        } else {
            SIconCacheKey key{std::string(theme), std::string(name), size};
            gIconCacheLru.emplace_front(std::move(key), url);
            gIconCacheIndex.emplace(gIconCacheLru.front().first, gIconCacheLru.begin());
            while (gIconCacheLru.size() > kMaxIconCacheEntries) {
                gIconCacheIndex.erase(gIconCacheLru.back().first);
                gIconCacheLru.pop_back();
            }
        }
        return url;
    }

    std::vector<std::pair<std::string, std::string>> CIconResolver::installedThemes() {
        std::unordered_set<std::string>                  seen;
        std::vector<std::pair<std::string, std::string>> out;
        std::error_code                                  ec;
        for (const auto& base : baseDirs()) {
            ec.clear();
            std::filesystem::directory_iterator it(base, ec);
            while (!ec && it != std::filesystem::directory_iterator{}) {
                const auto entryPath = it->path();
                it.increment(ec);
                const std::string id    = entryPath.filename().string();
                const auto        index = entryPath / "index.theme";
                if (seen.contains(id) || !isRegularFilePath(index.c_str()))
                    continue;
                seen.insert(id);
                const auto hdr = readThemeHeader(index);
                if (!hdr || !hdr->hasDirectories || hdr->hidden)
                    continue;
                out.emplace_back(id, hdr->displayName.empty() ? id : hdr->displayName);
            }
        }
        std::ranges::sort(out, [](const auto& a, const auto& b) { return asciiLessIgnoreCase(a.second, b.second); });
        return out;
    }

    std::vector<std::string> CIconResolver::themeIconNames(std::string_view theme) {
        const auto loaded = loadThemeShared(theme);
        if (!loaded)
            return {};
        std::set<std::string> names;
        std::error_code       ec;
        for (const auto& root : loaded->roots) {
            for (const auto& dir : loaded->dirs) {
                ec.clear();
                std::filesystem::directory_iterator it(root / dir.path, ec);
                while (!ec && it != std::filesystem::directory_iterator{}) {
                    const std::string filename = it->path().filename().string();
                    it.increment(ec);
                    const std::size_t dot = filename.rfind('.');
                    if (dot == std::string::npos)
                        continue;
                    const std::string_view stem = std::string_view(filename).substr(0, dot);
                    const std::string_view ext  = std::string_view(filename).substr(dot + 1);
                    if (std::ranges::find(kExtensions, ext) != kExtensions.end() && !stem.ends_with("-symbolic"))
                        names.emplace(stem);
                }
            }
        }
        return {names.begin(), names.end()};
    }

    void CIconResolver::reloadSystemTheme() {
        std::scoped_lock lock(gSystemThemeMutex);
        gSystemTheme.reset();
    }

    std::string CIconResolver::systemTheme(std::string_view qtThemeHint) {
        std::scoped_lock lock(gSystemThemeMutex);
        if (gSystemTheme)
            return *gSystemTheme;
        gSystemTheme = detectSystemTheme(qtThemeHint, std::nullopt, true);
        return *gSystemTheme;
    }

    std::string CIconResolver::systemThemeWithPortalHint(std::string_view qtThemeHint, std::optional<std::string> portalHint) {
        std::scoped_lock lock(gSystemThemeMutex);
        if (gSystemTheme)
            return *gSystemTheme;
        gSystemTheme = detectSystemTheme(qtThemeHint, portalHint, false);
        return *gSystemTheme;
    }

    std::size_t CIconResolver::cacheSize() {
        std::scoped_lock lock(gIconCacheMutex);
        return gIconCacheLru.size();
    }

    void CIconResolver::clearCache() {
        std::scoped_lock lock(gIconCacheMutex);
        gIconCacheIndex.clear();
        gIconCacheLru.clear();
    }

} // namespace loaf
