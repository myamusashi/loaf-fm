#include "desktop_launcher.hpp"

#include "../core/mount_uri_util.hpp"

#include <array>
#include <cctype>
#include <format>
#include <utility>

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

    } // namespace

    std::vector<std::string> CDesktopLauncher::expandExec(const SDesktopApp& app, const std::vector<std::filesystem::path>& files) {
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

    std::vector<std::string> CDesktopLauncher::tokenize(std::string_view input) {
        return tokenizeCore(input).first;
    }

    std::optional<std::vector<std::string>> CDesktopLauncher::tokenizeStrict(std::string_view input) {
        auto [tokens, valid] = tokenizeCore(input);
        if (valid && !tokens.empty())
            return std::move(tokens);
        return std::nullopt;
    }

    bool CDesktopLauncher::usesShellSyntax(std::string_view command) {
        return command.find_first_of("|&;><`$(){}*?\n") != std::string_view::npos;
    }

    std::string CDesktopLauncher::commandScript(std::string_view command) {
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
