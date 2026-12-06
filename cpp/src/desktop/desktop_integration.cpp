#include "desktop_integration.hpp"

#include "../core/message.hpp"
#include "../core/util.hpp"
#include "desktop_launcher.hpp"
#include "terminal_resolver.hpp"

#include <iterator>
#include <string>

namespace loaf {

    TResult<void> CDesktopIntegration::launchApp(const SDesktopApp& app, const std::vector<std::filesystem::path>& files) {
        auto argv = CDesktopLauncher::expandExec(app, files);
        if (argv.empty())
            return std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::NotifyEmptyExec).toJsonString()));
        if (app.terminal) {
            if (const auto term = CTerminalResolver::terminalCommand()) {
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

} // namespace loaf
