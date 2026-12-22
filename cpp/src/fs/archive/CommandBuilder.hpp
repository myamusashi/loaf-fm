#pragma once

#include "../../core/Error.hpp"
#include "Service.hpp"

#include "qbytearray.h"
#include "qstring.h"
#include "qstringlist.h"

#include <filesystem>
#include <optional>
#include <span>
#include <string_view>

namespace loaf::archive {

    struct SToolCommand {
        QString                   program;
        QStringList               args;
        QString                   workingDir;
        std::optional<QByteArray> stdinData;
        bool                      isTar = false;
    };

    [[nodiscard]] bool                  isTarKind(EArchiveKind kind) noexcept;
    [[nodiscard]] TResult<SToolCommand> buildCompressCommand(const std::filesystem::path& archivePath, std::span<const std::filesystem::path> sources, std::string_view format,
                                                             std::string_view password);
    [[nodiscard]] TResult<SToolCommand> buildExtractCommand(const std::filesystem::path& archivePath, const std::filesystem::path& destDir, std::string_view password);
    [[nodiscard]] TResult<SToolCommand> buildListCommand(const std::filesystem::path& archivePath, std::string_view password);

} // namespace loaf::archive
