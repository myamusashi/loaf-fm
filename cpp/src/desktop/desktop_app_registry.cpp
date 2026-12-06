#include "desktop_app_registry.hpp"

#include "../core/util.hpp"

#include <sys/stat.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <format>
#include <fstream>
#include <mutex>
#include <set>
#include <sstream>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace loaf {
    namespace {

        bool eqIgnoreCase(std::string_view a, std::string_view b) {
            if (a.size() != b.size())
                return false;
            for (std::size_t i = 0; i < a.size(); ++i) {
                if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i])))
                    return false;
            }
            return true;
        }

        std::optional<std::string> readTextFile(const std::filesystem::path& path) {
            std::ifstream in(path);
            if (!in.is_open())
                return std::nullopt;
            std::ostringstream ss;
            ss << in.rdbuf();
            return ss.str();
        }

        std::vector<std::string> splitLines(std::string_view text) {
            std::vector<std::string> lines;
            std::size_t              start = 0;
            while (start < text.size()) {
                std::size_t end = text.find('\n', start);
                if (end == std::string_view::npos)
                    end = text.size();
                std::string_view line = text.substr(start, end - start);
                if (!line.empty() && line.back() == '\r')
                    line.remove_suffix(1);
                lines.emplace_back(line);
                start = end < text.size() ? end + 1 : end;
            }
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

        std::mutex                              gAppsMutex;
        std::optional<std::vector<SDesktopApp>> gAppsCache;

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
                std::istringstream ss(env);
                std::string        item;
                while (std::getline(ss, item, ':')) {
                    if (!item.empty())
                        desktops.push_back(toLowerCopy(item));
                }
            }
            std::vector<std::filesystem::path> dirs;
            dirs.push_back(configHome());
            const char*       cfgDirs    = std::getenv("XDG_CONFIG_DIRS");
            const std::string cfgDirsStr = (cfgDirs != nullptr && cfgDirs[0] != '\0') ? cfgDirs : "/etc/xdg";
            {
                std::istringstream ss(cfgDirsStr);
                std::string        item;
                while (std::getline(ss, item, ':')) {
                    if (!item.empty())
                        dirs.emplace_back(item);
                }
            }
            dirs.push_back(dataHome() / "applications");
            for (const auto& d : dataDirs())
                dirs.push_back(d / "applications");

            std::vector<std::filesystem::path> out;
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
            for (const std::string& rawLine : splitLines(content)) {
                const std::string line = trimCopy(rawLine);
                if (line.starts_with('[')) {
                    inGroup = line == group;
                    continue;
                }
                if (!inGroup)
                    continue;
                const std::size_t eq = line.find('=');
                if (eq == std::string::npos)
                    continue;
                if (!eqIgnoreCase(trimCopy(std::string_view(line).substr(0, eq)), mime))
                    continue;
                std::istringstream ss(line.substr(eq + 1));
                std::string        item;
                while (std::getline(ss, item, ';')) {
                    std::string t = trimCopy(item);
                    if (!t.empty())
                        out.push_back(std::move(t));
                }
            }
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

        bool                                         inGroup = false;
        std::unordered_map<std::string, std::string> kv;
        for (const std::string& rawLine : splitLines(*content)) {
            const std::string line = trimCopy(rawLine);
            if (line.empty() || line.starts_with('#'))
                continue;
            if (line.starts_with('[')) {
                inGroup = line == "[Desktop Entry]";
                continue;
            }
            if (!inGroup)
                continue;
            const std::size_t eq = line.find('=');
            if (eq != std::string::npos)
                kv.try_emplace(trimCopy(std::string_view(line).substr(0, eq)), trimCopy(std::string_view(line).substr(eq + 1)));
        }

        const auto get = [&](const std::string& k) -> std::string {
            const auto it = kv.find(k);
            return it != kv.end() ? it->second : std::string{};
        };
        const auto isTrue = [&](const std::string& k) { return eqIgnoreCase(get(k), "true"); };

        if (get("Type") != "Application" || isTrue("Hidden"))
            return std::nullopt;
        const std::string exec = get("Exec");
        if (exec.empty())
            return std::nullopt;

        const std::string tryExec = get("TryExec");
        if (!tryExec.empty()) {
            std::error_code ec;
            const bool      ok = tryExec.starts_with('/') ? (std::filesystem::exists(tryExec, ec) && !ec) : which(tryExec).has_value();
            if (!ok)
                return std::nullopt;
        }

        std::string name;
        for (const std::string& code : localeChain()) {
            if (const auto it = kv.find(std::format("Name[{}]", code)); it != kv.end()) {
                name = it->second;
                break;
            }
        }
        if (name.empty())
            name = get("Name");
        if (name.empty())
            return std::nullopt;

        std::vector<std::string> mimes;
        {
            std::istringstream ss(get("MimeType"));
            std::string        item;
            while (std::getline(ss, item, ';')) {
                std::string t = trimCopy(item);
                if (!t.empty())
                    mimes.push_back(std::move(t));
            }
        }

        return SDesktopApp{
            .id        = std::string(id),
            .name      = std::move(name),
            .exec      = exec,
            .icon      = get("Icon"),
            .mimes     = std::move(mimes),
            .terminal  = isTrue("Terminal"),
            .noDisplay = isTrue("NoDisplay"),
            .path      = path,
        };
    }

    std::vector<SDesktopApp> CDesktopAppRegistry::allApps() {
        std::scoped_lock lock(gAppsMutex);
        if (gAppsCache)
            return *gAppsCache;
        std::unordered_set<std::string>   seen;
        std::vector<SDesktopApp>          apps;
        std::set<std::pair<dev_t, ino_t>> visitedDirs;
        for (const auto& dir : appDirs())
            scanAppDir(dir, "", seen, apps, visitedDirs, 0);
        std::ranges::sort(apps, [](const SDesktopApp& a, const SDesktopApp& b) { return toLowerCopy(a.name) < toLowerCopy(b.name); });
        gAppsCache = apps;
        return apps;
    }

    void CDesktopAppRegistry::invalidateApps() {
        std::scoped_lock lock(gAppsMutex);
        gAppsCache.reset();
    }

    std::optional<SDesktopApp> CDesktopAppRegistry::findApp(std::string_view id) {
        if (id.ends_with(".desktop"))
            id.remove_suffix(8);
        for (const auto& app : allApps()) {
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
        return defaultForIn(allApps(), mime);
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
        const auto               apps = allApps();
        std::vector<SDesktopApp> list;
        for (const auto& app : apps) {
            if (std::ranges::any_of(app.mimes, [&](const std::string& m) { return mimeCovers(m, mime); }))
                list.push_back(app);
        }
        if (const auto def = defaultForIn(apps, mime)) {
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
