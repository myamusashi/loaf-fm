#include "AppRegistry.hpp"

#include "../core/Util.hpp"

#include <sys/stat.h>

#include <algorithm>
#include <cstdlib>
#include <flat_map>
#include <format>
#include <memory>
#include <mutex>
#include <set>
#include <string_view>
#include <unordered_set>
#include <utility>

namespace loaf {
    namespace {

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
        const auto isTrue = [&](std::string_view k) { return equalsIgnoreCase(getView(k), "true"); };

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

} // namespace loaf
