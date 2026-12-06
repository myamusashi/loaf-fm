#include "desktop_app_registry.hpp"

#include "../core/util.hpp"

#include <sys/stat.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <flat_map>
#include <format>
#include <fstream>
#include <memory>
#include <mutex>
#include <set>
#include <string_view>
#include <unordered_set>
#include <utility>

namespace loaf {
    namespace {

        [[nodiscard]] constexpr bool isAsciiSpace(unsigned char c) noexcept {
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

        bool eqIgnoreCase(std::string_view a, std::string_view b) noexcept {
            if (a.size() != b.size())
                return false;
            for (std::size_t i = 0; i < a.size(); ++i) {
                if (toAsciiLowerByte(static_cast<unsigned char>(a[i])) != toAsciiLowerByte(static_cast<unsigned char>(b[i])))
                    return false;
            }
            return true;
        }

        template <typename Fn>
        void forEachLine(std::string_view text, Fn&& fn) {
            std::size_t start = 0;
            while (start < text.size()) {
                std::size_t end = text.find('\n', start);
                if (end == std::string_view::npos)
                    end = text.size();
                std::string_view line = text.substr(start, end - start);
                if (!line.empty() && line.back() == '\r')
                    line.remove_suffix(1);
                fn(line);
                start = end < text.size() ? end + 1 : end;
            }
        }

        template <typename Fn>
        void forEachSplit(std::string_view text, char delim, Fn&& fn) {
            std::size_t start = 0;
            while (start < text.size()) {
                const std::size_t pos = text.find(delim, start);
                const std::size_t end = (pos == std::string_view::npos) ? text.size() : pos;
                fn(text.substr(start, end - start));
                if (pos == std::string_view::npos)
                    break;
                start = pos + 1;
            }
        }

        std::optional<std::string> readTextFile(const std::filesystem::path& path) {
            std::ifstream in(path, std::ios::binary | std::ios::ate);
            if (!in.is_open())
                return std::nullopt;
            const auto sz = in.tellg();
            if (sz < 0)
                return std::nullopt;
            std::string out(static_cast<std::size_t>(sz), '\0');
            in.seekg(0, std::ios::beg);
            if (!out.empty() && !in.read(out.data(), static_cast<std::streamsize>(out.size())))
                return std::nullopt;
            return out;
        }

        std::vector<std::string> splitLines(std::string_view text) {
            std::vector<std::string> lines;
            forEachLine(text, [&](std::string_view line) { lines.emplace_back(line); });
            return lines;
        }

        std::vector<std::string> localeChain() {
            std::string raw;
            for (const char* var : {"LC_ALL", "LC_MESSAGES", "LANG"}) {
                if (const char* val = std::getenv(var); val != nullptr && val[0] != '\0') {
                    raw = val;
                    break;
                }
            }
            const std::size_t cut = raw.find_first_of(".@");
            if (cut != std::string::npos)
                raw.resize(cut);
            std::ranges::replace(raw, '-', '_');

            std::vector<std::string> chain;
            if (!raw.empty() && raw != "C" && raw != "POSIX") {
                chain.push_back(raw);
                if (const std::size_t us = raw.find('_'); us != std::string::npos)
                    chain.push_back(raw.substr(0, us));
            }
            return chain;
        }

        std::mutex                                      gAppsMutex;
        std::shared_ptr<const std::vector<SDesktopApp>> gAppsCache;

        void scanAppDir(const std::filesystem::path& dir, const std::string& prefix, std::unordered_set<std::string>& seen, std::vector<SDesktopApp>& out,
                        std::set<std::pair<dev_t, ino_t>>& visitedDirs, int depth) {
            constexpr int kMaxAppDirDepth = 8;
            if (depth > kMaxAppDirDepth)
                return;
            struct stat dirSt{};
            if (::stat(dir.c_str(), &dirSt) != 0 || !S_ISDIR(dirSt.st_mode))
                return;
            if (!visitedDirs.emplace(dirSt.st_dev, dirSt.st_ino).second)
                return;
            std::error_code                     ec;
            std::filesystem::directory_iterator it(dir, ec);
            if (ec)
                return;
            while (!ec && it != std::filesystem::directory_iterator{}) {
                const auto        p     = it->path();
                const std::string fname = p.filename().string();
                std::error_code   dirEc;
                if (std::filesystem::is_directory(p, dirEc) && !dirEc) {
                    scanAppDir(p, prefix + fname + "-", seen, out, visitedDirs, depth + 1);
                    it.increment(ec);
                    continue;
                }
                if (fname.ends_with(".desktop")) {
                    const std::string id = prefix + fname.substr(0, fname.size() - 8);
                    if (seen.insert(id).second) {
                        if (auto app = CDesktopAppRegistry::parseDesktopFile(p, id))
                            out.push_back(std::move(*app));
                    }
                }
                it.increment(ec);
            }
        }

        std::vector<std::filesystem::path> mimeappsFiles() {
            std::vector<std::string> desktops;
            if (const char* env = std::getenv("XDG_CURRENT_DESKTOP"); env != nullptr) {
                forEachSplit(env, ':', [&](std::string_view item) {
                    if (!item.empty())
                        desktops.push_back(toLowerCopy(item));
                });
            }
            std::vector<std::filesystem::path> dirs;
            dirs.push_back(configHome());
            const char*            cfgDirs    = std::getenv("XDG_CONFIG_DIRS");
            const std::string_view cfgDirsStr = (cfgDirs != nullptr && cfgDirs[0] != '\0') ? std::string_view(cfgDirs) : std::string_view("/etc/xdg");
            forEachSplit(cfgDirsStr, ':', [&](std::string_view item) {
                if (!item.empty())
                    dirs.emplace_back(item);
            });
            dirs.push_back(dataHome() / "applications");
            for (const auto& d : dataDirs())
                dirs.push_back(d / "applications");

            std::vector<std::filesystem::path> out;
            out.reserve(dirs.size() * (desktops.size() + 1));
            for (const auto& d : dirs) {
                for (const auto& de : desktops)
                    out.push_back(d / (de + "-mimeapps.list"));
                out.push_back(d / "mimeapps.list");
            }
            return out;
        }

        std::vector<std::string> groupValues(std::string_view content, std::string_view group, std::string_view mime) {
            bool                     inGroup = false;
            std::vector<std::string> out;
            forEachLine(content, [&](std::string_view rawLine) {
                const std::string_view line = trimView(rawLine);
                if (line.starts_with('[')) {
                    inGroup = (line == group);
                    return;
                }
                if (!inGroup)
                    return;
                const std::size_t eq = line.find('=');
                if (eq == std::string_view::npos)
                    return;
                if (!eqIgnoreCase(trimView(line.substr(0, eq)), mime))
                    return;
                forEachSplit(line.substr(eq + 1), ';', [&](std::string_view item) {
                    const std::string_view t = trimView(item);
                    if (!t.empty())
                        out.emplace_back(t);
                });
            });
            return out;
        }

    } // namespace

    std::vector<std::filesystem::path> CDesktopAppRegistry::appDirs() {
        std::vector<std::filesystem::path> candidates;
        candidates.push_back(dataHome() / "applications");
        candidates.push_back(dataHome() / "flatpak/exports/share/applications");
        for (const auto& d : dataDirs())
            candidates.push_back(d / "applications");

        std::unordered_set<std::string>    seen;
        std::vector<std::filesystem::path> out;
        std::error_code                    ec;
        for (auto& d : candidates) {
            if (std::filesystem::is_directory(d, ec) && !ec && seen.insert(d.string()).second)
                out.push_back(std::move(d));
        }
        return out;
    }

    std::optional<SDesktopApp> CDesktopAppRegistry::parseDesktopFile(const std::filesystem::path& path, std::string_view id) {
        const auto content = readTextFile(path);
        if (!content)
            return std::nullopt;

        bool                                              inGroup = false;
        std::flat_map<std::string_view, std::string_view> kv;
        forEachLine(*content, [&](std::string_view rawLine) {
            const std::string_view line = trimView(rawLine);
            if (line.empty() || line.starts_with('#'))
                return;
            if (line.starts_with('[')) {
                inGroup = (line == "[Desktop Entry]");
                return;
            }
            if (!inGroup)
                return;
            const std::size_t eq = line.find('=');
            if (eq != std::string_view::npos)
                kv.try_emplace(trimView(line.substr(0, eq)), trimView(line.substr(eq + 1)));
        });

        const auto getView = [&](std::string_view k) -> std::string_view {
            const auto it = kv.find(k);
            return it != kv.end() ? it->second : std::string_view{};
        };
        const auto isTrue = [&](std::string_view k) { return eqIgnoreCase(getView(k), "true"); };

        if (getView("Type") != "Application" || isTrue("Hidden"))
            return std::nullopt;
        const std::string_view execView = getView("Exec");
        if (execView.empty())
            return std::nullopt;

        const std::string_view tryExec = getView("TryExec");
        if (!tryExec.empty()) {
            std::error_code ec;
            const bool      ok = tryExec.starts_with('/') ? (std::filesystem::exists(tryExec, ec) && !ec) : which(tryExec).has_value();
            if (!ok)
                return std::nullopt;
        }

        std::string_view nameView;
        for (const std::string& code : localeChain()) {
            const std::string localizedKey = std::format("Name[{}]", code);
            if (const auto it = kv.find(localizedKey); it != kv.end()) {
                nameView = it->second;
                break;
            }
        }
        if (nameView.empty())
            nameView = getView("Name");
        if (nameView.empty())
            return std::nullopt;

        std::vector<std::string> mimes;
        forEachSplit(getView("MimeType"), ';', [&](std::string_view item) {
            const std::string_view t = trimView(item);
            if (!t.empty())
                mimes.emplace_back(t);
        });

        return SDesktopApp{
            .id        = std::string(id),
            .name      = std::string(nameView),
            .exec      = std::string(execView),
            .icon      = std::string(getView("Icon")),
            .mimes     = std::move(mimes),
            .terminal  = isTrue("Terminal"),
            .noDisplay = isTrue("NoDisplay"),
            .path      = path,
        };
    }

    std::shared_ptr<const std::vector<SDesktopApp>> CDesktopAppRegistry::allAppsShared() {
        std::scoped_lock lock(gAppsMutex);
        if (gAppsCache)
            return gAppsCache;
        std::unordered_set<std::string>   seen;
        auto                              apps = std::make_shared<std::vector<SDesktopApp>>();
        std::set<std::pair<dev_t, ino_t>> visitedDirs;
        for (const auto& dir : appDirs())
            scanAppDir(dir, "", seen, *apps, visitedDirs, 0);
        std::ranges::sort(*apps, [](const SDesktopApp& a, const SDesktopApp& b) { return asciiLessIgnoreCase(a.name, b.name); });
        gAppsCache = apps;
        return gAppsCache;
    }

    std::vector<SDesktopApp> CDesktopAppRegistry::allApps() {
        return *allAppsShared();
    }

    void CDesktopAppRegistry::invalidateApps() {
        std::scoped_lock lock(gAppsMutex);
        gAppsCache.reset();
    }

    std::optional<SDesktopApp> CDesktopAppRegistry::findApp(std::string_view id) {
        if (id.ends_with(".desktop"))
            id.remove_suffix(8);
        const auto apps = allAppsShared();
        for (const auto& app : *apps) {
            if (app.id == id)
                return app;
        }
        return std::nullopt;
    }

    bool CDesktopAppRegistry::mimeCovers(std::string_view declared, std::string_view mime) {
        const std::string d = toLowerCopy(trimCopy(declared));
        const std::string m = toLowerCopy(trimCopy(mime));
        if (d.empty() || m.empty())
            return false;
        if (d == m || d == "*/*" || d == "all/all")
            return true;
        if (d.ends_with("/*")) {
            const std::string_view prefix = std::string_view(d).substr(0, d.size() - 2);
            const std::size_t      slash  = m.find('/');
            return slash != std::string::npos && std::string_view(m).substr(0, slash) == prefix;
        }
        static constexpr std::array<std::pair<std::string_view, std::string_view>, 7> kAliases = {{
            {"image/jpg", "image/jpeg"},
            {"image/pjpeg", "image/jpeg"},
            {"application/x-zip-compressed", "application/zip"},
            {"application/x-7z-compressed", "application/x-7z"},
            {"text/xml", "application/xml"},
            {"text/markdown", "text/x-markdown"},
            {"application/x-pdf", "application/pdf"},
        }};
        return std::ranges::any_of(kAliases, [&](const auto& pair) { return (d == pair.first && m == pair.second) || (d == pair.second && m == pair.first); });
    }

    std::optional<SDesktopApp> CDesktopAppRegistry::defaultFor(std::string_view mime) {
        const auto apps = allAppsShared();
        return defaultForIn(*apps, mime);
    }

    std::optional<SDesktopApp> CDesktopAppRegistry::defaultForIn(const std::vector<SDesktopApp>& apps, std::string_view mime) {
        if (mime.empty())
            return std::nullopt;
        const auto installed = [&](std::string_view id) -> std::optional<SDesktopApp> {
            if (id.ends_with(".desktop"))
                id.remove_suffix(8);
            for (const auto& app : apps) {
                if (app.id == id)
                    return app;
            }
            return std::nullopt;
        };

        std::unordered_set<std::string> removed;
        std::vector<std::string>        files;
        for (const auto& p : mimeappsFiles()) {
            if (auto c = readTextFile(p))
                files.push_back(std::move(*c));
        }

        for (const std::string& content : files) {
            for (std::string r : groupValues(content, "[Removed Associations]", mime)) {
                if (r.ends_with(".desktop"))
                    r.resize(r.size() - 8);
                removed.insert(std::move(r));
            }
            for (const std::string& id : groupValues(content, "[Default Applications]", mime)) {
                if (auto app = installed(id))
                    return app;
            }
        }
        for (const std::string& content : files) {
            for (const std::string& id : groupValues(content, "[Added Associations]", mime)) {
                std::string stripped = id;
                if (stripped.ends_with(".desktop"))
                    stripped.resize(stripped.size() - 8);
                if (removed.contains(stripped))
                    continue;
                if (auto app = installed(id))
                    return app;
            }
        }
        for (const auto& app : apps) {
            if (removed.contains(app.id))
                continue;
            if (std::ranges::any_of(app.mimes, [&](const std::string& m) { return mimeCovers(m, mime); }))
                return app;
        }
        return std::nullopt;
    }

    std::vector<SDesktopApp> CDesktopAppRegistry::appsForMime(std::string_view mime) {
        const auto               apps = allAppsShared();
        std::vector<SDesktopApp> list;
        for (const auto& app : *apps) {
            if (std::ranges::any_of(app.mimes, [&](const std::string& m) { return mimeCovers(m, mime); }))
                list.push_back(app);
        }
        if (const auto def = defaultForIn(*apps, mime)) {
            const auto it = std::ranges::find_if(list, [&](const SDesktopApp& a) { return a.id == def->id; });
            if (it != list.end() && it != list.begin())
                std::rotate(list.begin(), it, it + 1);
        }
        return list;
    }

    TResult<void> CDesktopAppRegistry::setDefaultApp(std::string_view mime, std::string_view id) {
        const std::string desktop  = id.ends_with(".desktop") ? std::string(id) : std::format("{}.desktop", id);
        const auto        path     = configHome() / "mimeapps.list";
        const std::string existing = readTextFile(path).value_or("");
        const std::string updated  = setDefaultIn(existing, mime, desktop);
        if (auto res = writeAtomic(path, updated); !res)
            return std::unexpected(res.error());
        invalidateApps();
        return {};
    }

    std::optional<std::string> CDesktopAppRegistry::userDefaultApp(std::string_view mime) {
        const auto content = readTextFile(configHome() / "mimeapps.list");
        if (!content)
            return std::nullopt;
        const auto vals = groupValues(*content, "[Default Applications]", mime);
        if (vals.empty())
            return std::nullopt;
        std::string id = vals.front();
        if (id.ends_with(".desktop"))
            id.resize(id.size() - 8);
        return id;
    }

    TResult<void> CDesktopAppRegistry::clearDefaultApp(std::string_view mime) {
        const auto path     = configHome() / "mimeapps.list";
        const auto existing = readTextFile(path);
        if (!existing)
            return {};
        const std::string updated = clearDefaultIn(*existing, mime);
        if (updated != *existing) {
            if (auto res = writeAtomic(path, updated); !res)
                return std::unexpected(res.error());
            invalidateApps();
        }
        return {};
    }

    std::string CDesktopAppRegistry::clearDefaultIn(std::string_view existing, std::string_view mime) {
        bool                     inGroup = false;
        std::vector<std::string> kept;
        for (const std::string& line : splitLines(existing)) {
            const std::string t = trimCopy(line);
            if (t.starts_with('[')) {
                inGroup = t == "[Default Applications]";
                kept.push_back(line);
                continue;
            }
            const std::size_t eq    = t.find('=');
            const bool        match = inGroup && eq != std::string::npos && eqIgnoreCase(trimCopy(std::string_view(t).substr(0, eq)), mime);
            if (!match)
                kept.push_back(line);
        }
        std::string out;
        for (std::size_t i = 0; i < kept.size(); ++i) {
            if (i > 0)
                out.push_back('\n');
            out += kept[i];
        }
        out.push_back('\n');
        return out;
    }

    std::string CDesktopAppRegistry::setDefaultIn(std::string_view existing, std::string_view mime, std::string_view desktop) {
        std::vector<std::string>   lines    = splitLines(existing);
        const std::string          entry    = std::format("{}={}", mime, desktop);
        bool                       inGroup  = false;
        bool                       replaced = false;
        std::optional<std::size_t> groupEnd;
        std::size_t                i = 0;
        while (i < lines.size()) {
            const std::string t = trimCopy(lines[i]);
            if (t.starts_with('[')) {
                if (inGroup && !groupEnd)
                    groupEnd = i;
                inGroup = t == "[Default Applications]";
                ++i;
                continue;
            }
            if (inGroup) {
                const std::size_t eq = t.find('=');
                if (eq != std::string::npos && eqIgnoreCase(trimCopy(std::string_view(t).substr(0, eq)), mime)) {
                    if (replaced) {
                        lines.erase(lines.begin() + static_cast<std::ptrdiff_t>(i));
                        continue;
                    }
                    lines[i] = entry;
                    replaced = true;
                }
            }
            ++i;
        }

        if (!replaced) {
            const bool hasGroup = std::ranges::any_of(lines, [](const std::string& l) { return trimCopy(l) == "[Default Applications]"; });
            if (hasGroup) {
                std::size_t at = groupEnd.value_or(lines.size());
                while (at > 0 && trimCopy(lines[at - 1]).empty())
                    --at;
                lines.insert(lines.begin() + static_cast<std::ptrdiff_t>(at), entry);
            } else {
                if (!lines.empty() && !trimCopy(lines.back()).empty())
                    lines.emplace_back();
                lines.emplace_back("[Default Applications]");
                lines.push_back(entry);
            }
        }

        std::string out;
        for (std::size_t idx = 0; idx < lines.size(); ++idx) {
            if (idx > 0)
                out.push_back('\n');
            out += lines[idx];
        }
        out.push_back('\n');
        return out;
    }

} // namespace loaf
