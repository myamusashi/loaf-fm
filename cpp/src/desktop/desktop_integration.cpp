#include "desktop_integration.hpp"

#include "../core/message.hpp"
#include "../core/mount_uri_util.hpp"
#include "../core/settings_store.hpp"
#include "../core/util.hpp"
#include "icon_resolver.hpp"

#include "qjsonarray.h"
#include "qjsondocument.h"
#include "qjsonobject.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <format>
#include <fstream>
#include <sstream>

namespace loaf {
    namespace {

        std::string replaceAll(std::string text, std::string_view from, std::string_view to) {
            if (from.empty())
                return text;
            std::size_t pos = 0;
            while ((pos = text.find(from, pos)) != std::string::npos) {
                text.replace(pos, from.size(), to);
                pos += to.size();
            }
            return text;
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

        std::pair<std::vector<std::string>, bool> tokenizeCore(std::string_view input) {
            std::vector<std::string> tokens;
            std::string              current;
            std::optional<char>      quote;
            bool                     escaped  = false;
            bool                     hasToken = false;
            bool                     valid    = true;

            for (const char ch : input) {
                if (escaped) {
                    current.push_back(ch);
                    escaped = false;
                    continue;
                }
                if (ch == '\\' && quote != '\'') {
                    escaped = true;
                } else if ((ch == '"' || ch == '\'') && !quote) {
                    quote    = ch;
                    hasToken = true;
                } else if (quote && ch == *quote) {
                    quote.reset();
                } else if (std::isspace(static_cast<unsigned char>(ch)) != 0 && !quote) {
                    if (hasToken || !current.empty()) {
                        tokens.push_back(std::move(current));
                        current.clear();
                        hasToken = false;
                    }
                } else {
                    current.push_back(ch);
                }
            }
            if (escaped || quote)
                valid = false;
            if (hasToken || !current.empty())
                tokens.push_back(std::move(current));
            return {std::move(tokens), valid};
        }

        struct STerminalSpec {
            std::string_view                bin;
            std::vector<std::string>        execFlag;
            std::optional<SWorkdirStrategy> workdirStrategy;
        };

        const std::vector<STerminalSpec>& builtinTerminalSpecs() {
            static const std::vector<STerminalSpec> specs = {
                {"xdg-terminal-exec", {}, SWorkdirStrategy{EWorkdirStrategyKind::FlagJoin, "--dir="}},
                {"kgx", {"--"}, SWorkdirStrategy{EWorkdirStrategyKind::FlagJoin, "--working-directory="}},
                {"gnome-terminal", {"--"}, SWorkdirStrategy{EWorkdirStrategyKind::FlagJoin, "--working-directory="}},
                {"konsole", {"-e"}, SWorkdirStrategy{EWorkdirStrategyKind::FlagSep, "--workdir"}},
                {"kitty", {}, SWorkdirStrategy{EWorkdirStrategyKind::FlagSep, "-d"}},
                {"alacritty", {"-e"}, SWorkdirStrategy{EWorkdirStrategyKind::FlagSep, "--working-directory"}},
                {"foot", {}, SWorkdirStrategy{EWorkdirStrategyKind::FlagSep, "-D"}},
                {"wezterm", {"start", "--"}, SWorkdirStrategy{EWorkdirStrategyKind::WeztermStart, ""}},
                {"ghostty", {"-e"}, SWorkdirStrategy{EWorkdirStrategyKind::FlagJoin, "--working-directory="}},
                {"xfce4-terminal", {"-x"}, SWorkdirStrategy{EWorkdirStrategyKind::FlagJoin, "--working-directory="}},
                {"tilix", {"-e"}, SWorkdirStrategy{EWorkdirStrategyKind::FlagSep, "-w"}},
                {"xterm", {"-e"}, std::nullopt},
            };
            return specs;
        }

        std::string_view terminalDisplayName(std::string_view bin) {
            if (bin == "xdg-terminal-exec")
                return "System terminal launcher";
            if (bin == "kgx")
                return "GNOME Console";
            if (bin == "gnome-terminal")
                return "GNOME Terminal";
            if (bin == "konsole")
                return "Konsole";
            if (bin == "kitty")
                return "Kitty";
            if (bin == "alacritty")
                return "Alacritty";
            if (bin == "foot")
                return "Foot";
            if (bin == "wezterm")
                return "WezTerm";
            if (bin == "ghostty")
                return "Ghostty";
            if (bin == "xfce4-terminal")
                return "Xfce Terminal";
            if (bin == "tilix")
                return "Tilix";
            if (bin == "xterm")
                return "XTerm";
            return bin;
        }

        std::optional<SResolvedTerminal> parseTerminalCandidate(std::string_view cmdStr, const CDesktopIntegration::WhichFn& whichFn) {
            const auto tokens = CDesktopIntegration::tokenizeStrict(cmdStr);
            if (!tokens || tokens->empty())
                return std::nullopt;
            const auto p = whichFn((*tokens)[0]);
            if (!p)
                return std::nullopt;
            const std::string baseName = p->filename().string();
            const auto&       specs    = builtinTerminalSpecs();
            const auto        specIt   = std::ranges::find_if(specs, [&](const STerminalSpec& s) { return s.bin == baseName; });

            SResolvedTerminal resolved;
            resolved.bin = *p;
            resolved.args.assign(tokens->begin() + 1, tokens->end());
            if (specIt != specs.end()) {
                resolved.execFlag        = specIt->execFlag;
                resolved.workdirStrategy = specIt->workdirStrategy;
            } else {
                resolved.execFlag = {"-e"};
            }
            return resolved;
        }

        std::optional<std::string> readIniRawValue(const std::filesystem::path& path, std::string_view group, std::string_view key) {
            const auto content = readTextFile(path);
            if (!content)
                return std::nullopt;
            bool inGroup = group.empty();
            for (const std::string& rawLine : splitLines(*content)) {
                const std::string line = trimCopy(rawLine);
                if (line.starts_with('[') && line.ends_with(']') && line.size() >= 2) {
                    inGroup = std::string_view(line).substr(1, line.size() - 2) == group;
                    continue;
                }
                if (!inGroup)
                    continue;
                const std::size_t eq = line.find('=');
                if (eq == std::string::npos)
                    continue;
                if (trimCopy(std::string_view(line).substr(0, eq)) == key) {
                    const std::string val = trimCopy(std::string_view(line).substr(eq + 1));
                    if (!val.empty())
                        return val;
                }
            }
            return std::nullopt;
        }

        std::optional<SResolvedTerminal> resolveDesktopTerminalWith(std::string_view desktop, const CDesktopIntegration::WhichFn& whichFn, const std::filesystem::path& cfgDir) {
            const auto kde = [&]() -> std::optional<SResolvedTerminal> {
                const auto val = readIniRawValue(cfgDir / "kdeglobals", "General", "TerminalApplication");
                if (!val)
                    return std::nullopt;
                return parseTerminalCandidate(*val, whichFn);
            };
            const auto gsettings = [&]() -> std::optional<SResolvedTerminal> {
                const auto bin = whichFn("gsettings");
                if (!bin)
                    return std::nullopt;
                const auto res = runCapture(QString::fromStdString(bin->string()),
                                            {QStringLiteral("get"), QStringLiteral("org.gnome.desktop.default-applications.terminal"), QStringLiteral("exec")});
                if (!res.ok)
                    return std::nullopt;
                std::string exec = trimCopy(res.stdoutText);
                while (!exec.empty() && exec.front() == '\'')
                    exec.erase(exec.begin());
                while (!exec.empty() && exec.back() == '\'')
                    exec.pop_back();
                exec = trimCopy(exec);
                if (exec.empty())
                    return std::nullopt;
                return parseTerminalCandidate(exec, whichFn);
            };
            const auto xfce = [&]() -> std::optional<SResolvedTerminal> {
                const auto val = readIniRawValue(cfgDir / "xfce4/helpers.rc", "", "TerminalEmulator");
                if (!val)
                    return std::nullopt;
                return parseTerminalCandidate(*val, whichFn);
            };

            std::string desk(desktop);
            for (char& c : desk)
                c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));

            if (desk.find("GNOME") != std::string::npos) {
                if (auto r = gsettings())
                    return r;
                if (auto r = kde())
                    return r;
                return xfce();
            }
            if (desk.find("XFCE") != std::string::npos) {
                if (auto r = xfce())
                    return r;
                if (auto r = kde())
                    return r;
                return gsettings();
            }
            if (auto r = kde())
                return r;
            if (auto r = gsettings())
                return r;
            return xfce();
        }

    } // namespace

    std::pair<std::filesystem::path, std::vector<std::string>> SResolvedTerminal::forCommand() const {
        std::vector<std::string> fullArgs = args;
        for (const std::string& flag : execFlag) {
            if (flag == "start" && std::ranges::find(fullArgs, std::string_view("start")) != fullArgs.end())
                continue;
            fullArgs.push_back(flag);
        }
        return {bin, std::move(fullArgs)};
    }

    std::pair<std::filesystem::path, std::vector<std::string>> SResolvedTerminal::forOpenIn(const std::filesystem::path& dir) const {
        std::vector<std::string> fullArgs = args;
        const std::string        dirStr   = dir.string();
        if (workdirStrategy) {
            switch (workdirStrategy->kind) {
                case EWorkdirStrategyKind::FlagSep:
                    fullArgs.push_back(workdirStrategy->flag);
                    fullArgs.push_back(dirStr);
                    break;
                case EWorkdirStrategyKind::FlagJoin: fullArgs.push_back(workdirStrategy->flag + dirStr); break;
                case EWorkdirStrategyKind::WeztermStart:
                    if (std::ranges::find(fullArgs, std::string_view("start")) == fullArgs.end())
                        fullArgs.emplace_back("start");
                    fullArgs.emplace_back("--cwd");
                    fullArgs.push_back(dirStr);
                    break;
            }
        }
        return {bin, std::move(fullArgs)};
    }

    std::vector<std::string> CDesktopIntegration::expandExec(const SDesktopApp& app, const std::vector<std::filesystem::path>& files) {
        std::string cleaned             = replaceAll(app.exec, "@@u", "");
        cleaned                         = replaceAll(std::move(cleaned), "@@", "");
        const auto               tokens = tokenize(cleaned);
        std::vector<std::string> out;
        const auto               toUri = [](const std::filesystem::path& p) { return "file://" + encodeFilePath(p); };

        for (const std::string& tok : tokens) {
            if (tok == "%f") {
                if (!files.empty())
                    out.push_back(files.front().string());
            } else if (tok == "%F") {
                for (const auto& f : files)
                    out.push_back(f.string());
            } else if (tok == "%u") {
                if (!files.empty())
                    out.push_back(toUri(files.front()));
            } else if (tok == "%U") {
                for (const auto& f : files)
                    out.push_back(toUri(f));
            } else if (tok == "%i") {
                if (!app.icon.empty()) {
                    out.emplace_back("--icon");
                    out.push_back(app.icon);
                }
            } else if (tok == "%c") {
                out.push_back(app.name);
            } else if (tok == "%k") {
                out.push_back(app.path.string());
            } else if (tok == "%d" || tok == "%D" || tok == "%n" || tok == "%N" || tok == "%v" || tok == "%m") {
                continue;
            } else {
                std::string t = tok;
                if (t.find("%f") != std::string::npos)
                    t = replaceAll(std::move(t), "%f", files.empty() ? std::string_view{} : std::string_view(files.front().string()));
                if (t.find("%u") != std::string::npos)
                    t = replaceAll(std::move(t), "%u", files.empty() ? std::string{} : toUri(files.front()));
                t = replaceAll(std::move(t), "%%", "%");
                if (!t.empty())
                    out.push_back(std::move(t));
            }
        }
        return out;
    }

    std::vector<std::string> CDesktopIntegration::tokenize(std::string_view input) {
        return tokenizeCore(input).first;
    }

    std::optional<std::vector<std::string>> CDesktopIntegration::tokenizeStrict(std::string_view input) {
        auto [tokens, valid] = tokenizeCore(input);
        if (valid && !tokens.empty())
            return std::move(tokens);
        return std::nullopt;
    }

    std::string CDesktopIntegration::availableTerminalOptionsJson(std::string_view themeName) {
        const auto installed = CDesktopAppRegistry::allApps();
        QJsonArray options;
        for (const auto& spec : builtinTerminalSpecs()) {
            if (!which(spec.bin))
                continue;
            std::string iconName = "utilities-terminal";
            for (const auto& app : installed) {
                const auto toks = tokenize(app.exec);
                if (!toks.empty() && std::filesystem::path(toks.front()).filename().string() == spec.bin && !app.icon.empty()) {
                    iconName = app.icon;
                    break;
                }
            }
            QJsonObject obj;
            obj.insert(QStringLiteral("value"), QString::fromUtf8(spec.bin.data(), static_cast<qsizetype>(spec.bin.size())));
            const auto label = terminalDisplayName(spec.bin);
            obj.insert(QStringLiteral("label"), QString::fromUtf8(label.data(), static_cast<qsizetype>(label.size())));
            obj.insert(QStringLiteral("iconUrl"), QString::fromStdString(CIconResolver::resolve(themeName, iconName, 48)));
            obj.insert(QStringLiteral("icon"), QStringLiteral("terminal"));
            options.append(obj);
        }
        return QJsonDocument(options).toJson(QJsonDocument::Compact).toStdString();
    }

    std::optional<SResolvedTerminal> CDesktopIntegration::resolveTerminalWith(std::optional<std::string_view> envTerm, std::string_view desktop, const WhichFn& whichFn,
                                                                              const std::filesystem::path& cfgDir) {
        return resolveTerminalWithPreference(std::nullopt, envTerm, desktop, whichFn, cfgDir);
    }

    std::optional<SResolvedTerminal> CDesktopIntegration::resolveTerminalWithPreference(std::optional<std::string_view> preferredTerminal, std::optional<std::string_view> envTerm,
                                                                                        std::string_view desktop, const WhichFn& whichFn, const std::filesystem::path& cfgDir) {
        if (preferredTerminal && !trimCopy(*preferredTerminal).empty())
            return parseTerminalCandidate(*preferredTerminal, whichFn);
        if (envTerm) {
            if (auto r = parseTerminalCandidate(*envTerm, whichFn))
                return r;
        }
        if (const auto p = whichFn("xdg-terminal-exec")) {
            return SResolvedTerminal{
                .bin             = *p,
                .args            = {},
                .execFlag        = {},
                .workdirStrategy = SWorkdirStrategy{EWorkdirStrategyKind::FlagJoin, "--dir="},
            };
        }
        if (auto r = resolveDesktopTerminalWith(desktop, whichFn, cfgDir))
            return r;
        for (const auto& spec : builtinTerminalSpecs()) {
            if (const auto p = whichFn(spec.bin)) {
                return SResolvedTerminal{
                    .bin             = *p,
                    .args            = {},
                    .execFlag        = spec.execFlag,
                    .workdirStrategy = spec.workdirStrategy,
                };
            }
        }
        return std::nullopt;
    }

    std::optional<std::pair<std::filesystem::path, std::vector<std::string>>> CDesktopIntegration::terminalCommand() {
        std::optional<std::string> envTerm;
        if (const char* env = std::getenv("TERMINAL"); env != nullptr)
            envTerm = env;
        const char*       desk    = std::getenv("XDG_CURRENT_DESKTOP");
        const std::string desktop = desk != nullptr ? desk : "";
        const auto        res =
            resolveTerminalWith(envTerm ? std::optional<std::string_view>(*envTerm) : std::nullopt, desktop, [](std::string_view name) { return which(name); }, configHome());
        if (!res)
            return std::nullopt;
        return res->forCommand();
    }

    TResult<void> CDesktopIntegration::openTerminalIn(const std::filesystem::path& dir) {
        std::error_code ec;
        if (!std::filesystem::is_directory(dir, ec) || ec)
            return std::unexpected(SError::notFound(SMessage::key(EMessageKey::NotifyNoTerminal).toJsonString()));

        const auto                 preferred = CSettingsStore::get("preferredTerminal");
        std::optional<std::string> envTerm;
        if (const char* env = std::getenv("TERMINAL"); env != nullptr)
            envTerm = env;
        const char*       desk    = std::getenv("XDG_CURRENT_DESKTOP");
        const std::string desktop = desk != nullptr ? desk : "";

        const auto        res = resolveTerminalWithPreference(
            preferred ? std::optional<std::string_view>(*preferred) : std::nullopt, envTerm ? std::optional<std::string_view>(*envTerm) : std::nullopt, desktop,
            [](std::string_view name) { return which(name); }, configHome());
        if (!res)
            return std::unexpected(SError::notFound(SMessage::key(EMessageKey::NotifyNoTerminal).toJsonString()));

        const auto [bin, args] = res->forOpenIn(dir);
        QStringList qArgs;
        for (const auto& a : args)
            qArgs << QString::fromStdString(a);
        if (!spawnDetached(QString::fromStdString(bin.string()), qArgs, QString::fromStdString(dir.string())))
            return std::unexpected(SError::io("failed to spawn terminal"));
        return {};
    }

    TResult<void> CDesktopIntegration::launchApp(const SDesktopApp& app, const std::vector<std::filesystem::path>& files) {
        auto argv = expandExec(app, files);
        if (argv.empty())
            return std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::NotifyEmptyExec).toJsonString()));
        if (app.terminal) {
            if (const auto term = terminalCommand()) {
                std::vector<std::string> full;
                full.push_back(term->first.string());
                full.insert(full.end(), term->second.begin(), term->second.end());
                full.insert(full.end(), std::make_move_iterator(argv.begin()), std::make_move_iterator(argv.end()));
                argv = std::move(full);
            }
        }
        QString         cwd;
        std::error_code ec;
        if (!files.empty()) {
            const auto parent = files.front().parent_path();
            if (!parent.empty() && std::filesystem::is_directory(parent, ec) && !ec)
                cwd = QString::fromStdString(parent.string());
        }
        QStringList qArgs;
        for (std::size_t i = 1; i < argv.size(); ++i)
            qArgs << QString::fromStdString(argv[i]);
        if (!spawnDetached(QString::fromStdString(argv.front()), qArgs, cwd))
            return std::unexpected(SError::io("failed to launch app"));
        return {};
    }

    bool CDesktopIntegration::usesShellSyntax(std::string_view command) {
        return command.find_first_of("|&;><`$(){}*?\n") != std::string_view::npos;
    }

    std::string CDesktopIntegration::commandScript(std::string_view command) {
        static constexpr std::array<std::string_view, 4> kPlaceholders = {"%f", "%F", "%u", "%U"};
        std::string                                      out(command);
        bool                                             replaced = false;
        for (const std::string_view ph : kPlaceholders) {
            if (out.find(ph) != std::string::npos) {
                out      = replaceAll(std::move(out), std::format("\"{}\"", ph), "\"$1\"");
                out      = replaceAll(std::move(out), std::format("'{}'", ph), "\"$1\"");
                out      = replaceAll(std::move(out), ph, "\"$1\"");
                replaced = true;
            }
        }
        if (!replaced && !usesShellSyntax(out))
            out += " \"$1\"";
        return out;
    }

} // namespace loaf
