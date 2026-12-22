#include "CommandBuilder.hpp"

#include "../../core/Util.hpp"

#include <format>

namespace loaf::archive {

    bool isTarKind(EArchiveKind kind) noexcept {
        return kind == EArchiveKind::Tar || kind == EArchiveKind::TarGz || kind == EArchiveKind::TarXz || kind == EArchiveKind::TarBz2 || kind == EArchiveKind::TarZst;
    }

    TResult<SToolCommand> buildCompressCommand(const std::filesystem::path& archivePath, std::span<const std::filesystem::path> sources, std::string_view format,
                                               std::string_view password) {
        if (sources.empty())
            return std::unexpected(SError{EErrorCode::InvalidArgument, "no sources to compress"});
        const std::filesystem::path baseDir = sources.front().parent_path();
        QStringList                 members;
        for (const auto& s : sources)
            members << QStringLiteral("./") + QString::fromStdString(s.filename().string());

        const QString qArchive = QString::fromStdString(archivePath.string());
        const QString qBaseDir = QString::fromStdString(baseDir.string());

        if (format == "tar" || format == "tar.gz" || format == "tar.xz" || format == "tar.bz2" || format == "tar.zst") {
            const auto tarBin = which("tar");
            if (!tarBin.has_value())
                return std::unexpected(SError{EErrorCode::MissingTool, "tar"});
            QStringList args;
            args << QStringLiteral("--force-local");
            if (format == "tar")
                args << QStringLiteral("-cf");
            else if (format == "tar.gz")
                args << QStringLiteral("-czf");
            else if (format == "tar.xz")
                args << QStringLiteral("-cJf");
            else if (format == "tar.bz2")
                args << QStringLiteral("-cjf");
            else
                args << QStringLiteral("--zstd") << QStringLiteral("-cf");
            args << qArchive << QStringLiteral("--") << members;
            return SToolCommand{QString::fromStdString(tarBin->string()), std::move(args), qBaseDir, std::nullopt, true};
        }

        if (format == "7z" || format == "zip_encrypted" || (!password.empty() && format == "zip")) {
            const auto sz = CArchiveService::sevenZipBinary();
            if (!sz.has_value())
                return std::unexpected(SError{EErrorCode::MissingTool, "7z"});
            QStringList args;
            args << QStringLiteral("a") << QStringLiteral("-y") << QStringLiteral("-bd") << (format == "7z" ? QStringLiteral("-t7z") : QStringLiteral("-tzip"));
            if (format != "7z" && !password.empty())
                args << QStringLiteral("-mem=AES256");
            std::optional<QByteArray> stdinPw;
            if (!password.empty()) {
                args << QStringLiteral("-p");
                if (format == "7z")
                    args << QStringLiteral("-mhe=on");
                stdinPw = QByteArray::fromStdString(std::format("{}\n{}\n", password, password));
            }
            args << QStringLiteral("--") << qArchive << members;
            return SToolCommand{QString::fromStdString(sz->string()), std::move(args), qBaseDir, std::move(stdinPw), false};
        }

        if (format == "zip") {
            if (const auto sz = CArchiveService::sevenZipBinary(); sz.has_value()) {
                QStringList args;
                args << QStringLiteral("a") << QStringLiteral("-tzip") << QStringLiteral("--") << qArchive << members;
                return SToolCommand{QString::fromStdString(sz->string()), std::move(args), qBaseDir, std::nullopt, false};
            }
            const auto zipBin = which("zip");
            if (!zipBin.has_value())
                return std::unexpected(SError{EErrorCode::MissingTool, "zip"});
            const QString safeArchive = qArchive.startsWith(QLatin1Char('-')) ? (QStringLiteral("./") + qArchive) : qArchive;
            QStringList   args;
            args << QStringLiteral("-r") << QStringLiteral("-q") << QStringLiteral("-y") << safeArchive << QStringLiteral("--") << members;
            return SToolCommand{QString::fromStdString(zipBin->string()), std::move(args), qBaseDir, std::nullopt, false};
        }

        return std::unexpected(SError{EErrorCode::Unsupported, "unsupported archive format"});
    }

    TResult<SToolCommand> buildExtractCommand(const std::filesystem::path& archivePath, const std::filesystem::path& destDir, std::string_view password) {
        const auto kind = CArchiveService::kindOf(archivePath);
        if (!kind.has_value())
            return std::unexpected(SError{EErrorCode::Unsupported, "not an archive"});

        const QString qArchive = QString::fromStdString(archivePath.string());
        const QString qDest    = QString::fromStdString(destDir.string());

        if (isTarKind(*kind)) {
            const auto tarBin = which("tar");
            if (!tarBin.has_value())
                return std::unexpected(SError{EErrorCode::MissingTool, "tar"});
            QStringList args;
            args << QStringLiteral("--force-local") << QStringLiteral("--no-same-owner") << QStringLiteral("--no-same-permissions");
            if (*kind == EArchiveKind::TarZst)
                args << QStringLiteral("--zstd");
            args << QStringLiteral("-xf") << qArchive << QStringLiteral("-C") << qDest;
            return SToolCommand{QString::fromStdString(tarBin->string()), std::move(args), {}, std::nullopt, true};
        }

        if (const auto sz = CArchiveService::sevenZipBinary(); sz.has_value()) {
            QStringList args;
            args << QStringLiteral("x") << QStringLiteral("-y") << QStringLiteral("-bd") << (QStringLiteral("-o") + qDest);
            // Without -p, 7-Zip asks for a password on stdin only when needed (-p alone means empty password).
            QByteArray stdinPw = password.empty() ? QByteArray("\n") : QByteArray::fromStdString(std::format("{}\n", password));
            args << QStringLiteral("--") << qArchive;
            return SToolCommand{QString::fromStdString(sz->string()), std::move(args), {}, std::move(stdinPw), false};
        }

        return std::unexpected(SError{EErrorCode::MissingTool, "7z"});
    }

    TResult<SToolCommand> buildListCommand(const std::filesystem::path& archivePath, std::string_view password) {
        const auto kind = CArchiveService::kindOf(archivePath);
        if (!kind.has_value())
            return std::unexpected(SError{EErrorCode::Unsupported, "not an archive"});

        const QString qArchive = QString::fromStdString(archivePath.string());
        if (isTarKind(*kind)) {
            const auto tarBin = which("tar");
            if (!tarBin.has_value())
                return std::unexpected(SError{EErrorCode::MissingTool, "tar"});
            QStringList args;
            args << QStringLiteral("--force-local");
            if (*kind == EArchiveKind::TarZst)
                args << QStringLiteral("--zstd");
            args << QStringLiteral("-tvf") << qArchive;
            return SToolCommand{QString::fromStdString(tarBin->string()), std::move(args), {}, std::nullopt, true};
        }

        if (const auto sz = CArchiveService::sevenZipBinary(); sz.has_value()) {
            QStringList args;
            args << QStringLiteral("l") << QStringLiteral("-slt");
            QByteArray stdinPw = password.empty() ? QByteArray("\n") : QByteArray::fromStdString(std::format("{}\n", password));
            args << QStringLiteral("--") << qArchive;
            return SToolCommand{QString::fromStdString(sz->string()), std::move(args), {}, std::move(stdinPw), false};
        }

        return std::unexpected(SError{EErrorCode::MissingTool, "7z"});
    }

} // namespace loaf::archive
