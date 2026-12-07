#include "XdgUserDirs.hpp"

#include "../../core/Message.hpp"
#include "../../core/Util.hpp"
#include "XdgCollectionsStore.hpp"

#include "qprocess.h"

#include <algorithm>
#include <array>
#include <fstream>
#include <functional>
#include <sstream>
#include <tuple>

namespace loaf {
    namespace {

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

        std::vector<SMenuFile> buildMenuTree(const std::filesystem::path& dir, const std::function<bool(const std::filesystem::path&)>& want, std::size_t depth) {
            std::vector<SMenuFile>              out;
            std::error_code                     ec;
            std::filesystem::directory_iterator it(dir, ec);
            if (ec)
                return out;
            while (!ec && it != std::filesystem::directory_iterator{}) {
                const auto        p    = it->path();
                const std::string name = p.filename().string();
                it.increment(ec);
                if (name.starts_with('.'))
                    continue;
                std::error_code dirEc;
                if (std::filesystem::is_directory(p, dirEc) && !dirEc) {
                    if (depth < 3) {
                        auto children = buildMenuTree(p, want, depth + 1);
                        if (!children.empty())
                            out.push_back(SMenuFile{name, p.string(), std::move(children)});
                    }
                } else if (want(p)) {
                    out.push_back(SMenuFile{name, p.string(), {}});
                }
            }
            std::ranges::sort(out, [](const SMenuFile& a, const SMenuFile& b) { return toLowerCopy(a.name) < toLowerCopy(b.name); });
            return out;
        }

    } // namespace

    std::vector<std::pair<std::string, std::filesystem::path>> CXdgUserDirs::parseUserDirs(std::string_view content, const std::filesystem::path& home) {
        std::vector<std::pair<std::string, std::filesystem::path>> out;
        for (const std::string& rawLine : splitLines(content)) {
            const std::string line = trimCopy(rawLine);
            if (line.starts_with('#'))
                continue;
            const std::size_t eq = line.find('=');
            if (eq == std::string::npos)
                continue;
            std::string key = trimCopy(std::string_view(line).substr(0, eq));
            if (!key.starts_with("XDG_") || !key.ends_with("_DIR") || key.size() <= 8)
                continue;
            key             = key.substr(4, key.size() - 8);
            std::string val = trimCopy(std::string_view(line).substr(eq + 1));
            while (!val.empty() && val.front() == '"')
                val.erase(val.begin());
            while (!val.empty() && val.back() == '"')
                val.pop_back();

            std::filesystem::path path;
            if (val.starts_with("$HOME")) {
                std::string rest = val.substr(5);
                while (!rest.empty() && rest.front() == '/')
                    rest.erase(rest.begin());
                path = rest.empty() ? home : (home / rest);
            } else if (val.starts_with('/')) {
                path = val;
            } else {
                continue;
            }
            if (path == home)
                continue;
            out.emplace_back(std::move(key), std::move(path));
        }
        return out;
    }

    std::vector<std::pair<std::string, std::filesystem::path>> CXdgUserDirs::userDirs() {
        const auto                                                                    home      = homeDir();
        const std::string                                                             content   = readTextFile(configHome() / "user-dirs.dirs").value_or("");
        auto                                                                          dirs      = parseUserDirs(content, home);
        static constexpr std::array<std::pair<std::string_view, std::string_view>, 8> kDefaults = {{
            {"DESKTOP", "Desktop"},
            {"DOWNLOAD", "Downloads"},
            {"TEMPLATES", "Templates"},
            {"PUBLICSHARE", "Public"},
            {"DOCUMENTS", "Documents"},
            {"MUSIC", "Music"},
            {"PICTURES", "Pictures"},
            {"VIDEOS", "Videos"},
        }};
        for (const auto& [key, name] : kDefaults) {
            if (std::ranges::none_of(dirs, [&](const auto& pair) { return pair.first == key; }))
                dirs.emplace_back(std::string(key), home / name);
        }
        return dirs;
    }

    std::optional<std::filesystem::path> CXdgUserDirs::userDir(std::string_view key) {
        for (const auto& [k, p] : userDirs()) {
            if (k == key)
                return p;
        }
        return std::nullopt;
    }

    std::vector<SPlace> CXdgUserDirs::defaultPlaces() {
        const auto          home = homeDir();
        std::vector<SPlace> out;
        out.push_back(SPlace{
            .id         = "home",
            .name       = SMessage::key(EMessageKey::PlaceHome).toJsonString(),
            .path       = home.string(),
            .icon       = "house",
            .systemIcon = "user-home",
            .kind       = "place",
        });

        const auto                                                                                       dirs      = userDirs();
        static constexpr std::array<std::tuple<std::string_view, std::string_view, std::string_view>, 6> kStandard = {{
            {"DESKTOP", "desktop", "user-desktop"},
            {"DOCUMENTS", "file-text", "folder-documents"},
            {"DOWNLOAD", "download", "folder-download"},
            {"PICTURES", "image", "folder-pictures"},
            {"MUSIC", "music", "folder-music"},
            {"VIDEOS", "video", "folder-videos"},
        }};
        std::error_code                                                                                  ec;
        for (const auto& [key, icon, sys] : kStandard) {
            const auto it = std::ranges::find_if(dirs, [&](const auto& pair) { return pair.first == key; });
            if (it == dirs.end() || !std::filesystem::is_directory(it->second, ec) || ec)
                continue;
            const std::string fname = it->second.filename().string();
            out.push_back(SPlace{
                .id         = std::string(key),
                .name       = SMessage::raw(fname.empty() ? std::string(key) : fname).toJsonString(),
                .path       = it->second.string(),
                .icon       = std::string(icon),
                .systemIcon = std::string(sys),
                .kind       = "place",
            });
        }

        for (const std::string_view name : {"Projects", "Projekte", "Projets", "Proyectos", "Projetos", "Проекты", "Progetti", "Projeler", "Development", "Dev", "Code"}) {
            const auto p = home / name;
            if (std::filesystem::is_directory(p, ec) && !ec) {
                const std::string fname = p.filename().string();
                out.push_back(SPlace{
                    .id         = "PROJECTS",
                    .name       = SMessage::raw(fname.empty() ? "Projects" : fname).toJsonString(),
                    .path       = p.string(),
                    .icon       = "code",
                    .systemIcon = "folder-development",
                    .kind       = "place",
                });
                break;
            }
        }

        for (const std::string_view name : {"Games", "Spiele", "Jeux", "Juegos", "Jogos", "Игры", "Giochi", "Oyunlar"}) {
            const auto p = home / name;
            if (std::filesystem::is_directory(p, ec) && !ec) {
                const std::string fname = p.filename().string();
                out.push_back(SPlace{
                    .id         = "GAMES",
                    .name       = SMessage::raw(fname.empty() ? "Games" : fname).toJsonString(),
                    .path       = p.string(),
                    .icon       = "game-controller",
                    .systemIcon = "applications-games",
                    .kind       = "place",
                });
                break;
            }
        }
        return out;
    }

    std::vector<SMenuFile> CXdgUserDirs::templates() {
        const auto dir = userDir("TEMPLATES");
        if (!dir)
            return {};
        return buildMenuTree(
            *dir,
            [](const std::filesystem::path& p) {
                std::error_code ec;
                return std::filesystem::is_regular_file(p, ec) && !ec;
            },
            0);
    }

    std::vector<std::filesystem::path> CXdgUserDirs::scriptDirs() {
        return {dataHome() / "nautilus/scripts", dataHome() / "loaf/scripts"};
    }

    std::vector<SMenuFile> CXdgUserDirs::scripts() {
        const auto isExec = [](const std::filesystem::path& p) {
            std::error_code ec;
            const auto      st = std::filesystem::status(p, ec);
            if (ec || !std::filesystem::is_regular_file(st))
                return false;
            const auto perms = st.permissions();
            return (perms & (std::filesystem::perms::owner_exec | std::filesystem::perms::group_exec | std::filesystem::perms::others_exec)) != std::filesystem::perms::none;
        };
        std::vector<SMenuFile> out;
        for (const auto& d : scriptDirs()) {
            auto tree = buildMenuTree(d, isExec, 0);
            out.insert(out.end(), std::make_move_iterator(tree.begin()), std::make_move_iterator(tree.end()));
        }
        return out;
    }

    TResult<void> CXdgUserDirs::runScript(const std::filesystem::path& script, const std::filesystem::path& currentDir, const std::vector<std::filesystem::path>& selected) {
        std::string paths;
        std::string uris;
        QStringList args;
        for (const auto& p : selected) {
            paths += p.string() + "\n";
            uris += CXdgCollectionsStore::uriFor(p) + "\n";
            args << QString::fromStdString(p.filename().string());
        }
        QProcess proc;
        proc.setProgram(QString::fromStdString(script.string()));
        proc.setArguments(args);
        proc.setWorkingDirectory(QString::fromStdString(currentDir.string()));
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("NAUTILUS_SCRIPT_SELECTED_FILE_PATHS"), QString::fromStdString(paths));
        env.insert(QStringLiteral("NAUTILUS_SCRIPT_SELECTED_URIS"), QString::fromStdString(uris));
        env.insert(QStringLiteral("NAUTILUS_SCRIPT_CURRENT_URI"), QString::fromStdString(CXdgCollectionsStore::uriFor(currentDir)));
        proc.setProcessEnvironment(env);
        if (!proc.startDetached())
            return std::unexpected(SError::io("failed to start script"));
        return {};
    }

} // namespace loaf
