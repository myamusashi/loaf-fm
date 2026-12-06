#pragma once

#include "../core/error.hpp"
#include "desktop_app_registry.hpp"

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace loaf {

    enum class EWorkdirStrategyKind {
        FlagSep,
        FlagJoin,
        WeztermStart,
    };

    struct SWorkdirStrategy {
        EWorkdirStrategyKind kind = EWorkdirStrategyKind::FlagSep;
        std::string          flag;

        bool                 operator==(const SWorkdirStrategy&) const = default;
    };

    struct SResolvedTerminal {
        std::filesystem::path                                                    bin;
        std::vector<std::string>                                                 args;
        std::vector<std::string>                                                 execFlag;
        std::optional<SWorkdirStrategy>                                          workdirStrategy;

        [[nodiscard]] std::pair<std::filesystem::path, std::vector<std::string>> forCommand() const;
        [[nodiscard]] std::pair<std::filesystem::path, std::vector<std::string>> forOpenIn(const std::filesystem::path& dir) const;
    };

    class CDesktopIntegration {
      public:
        using WhichFn = std::function<std::optional<std::filesystem::path>(std::string_view)>;

        [[nodiscard]] static std::vector<std::string>                expandExec(const SDesktopApp& app, const std::vector<std::filesystem::path>& files);
        [[nodiscard]] static std::vector<std::string>                tokenize(std::string_view input);
        [[nodiscard]] static std::optional<std::vector<std::string>> tokenizeStrict(std::string_view input);
        [[nodiscard]] static std::string                             availableTerminalOptionsJson(std::string_view themeName);
        [[nodiscard]] static std::optional<SResolvedTerminal>        resolveTerminalWith(std::optional<std::string_view> envTerm, std::string_view desktop, const WhichFn& whichFn,
                                                                                         const std::filesystem::path& cfgDir);
        [[nodiscard]] static std::optional<SResolvedTerminal>        resolveTerminalWithPreference(std::optional<std::string_view> preferredTerminal,
                                                                                                   std::optional<std::string_view> envTerm, std::string_view desktop,
                                                                                                   const WhichFn& whichFn, const std::filesystem::path& cfgDir);
        [[nodiscard]] static std::optional<std::pair<std::filesystem::path, std::vector<std::string>>> terminalCommand();
        [[nodiscard]] static TResult<void>                                                             openTerminalIn(const std::filesystem::path& dir);
        [[nodiscard]] static TResult<void> launchApp(const SDesktopApp& app, const std::vector<std::filesystem::path>& files);
        [[nodiscard]] static bool          usesShellSyntax(std::string_view command);
        [[nodiscard]] static std::string   commandScript(std::string_view command);
    };

} // namespace loaf
