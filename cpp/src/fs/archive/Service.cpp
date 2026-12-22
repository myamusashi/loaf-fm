#include "Service.hpp"

#include "../../core/AsyncProcess.hpp"
#include "../../core/Util.hpp"
#include "../file/OperationRunner.hpp"
#include "CommandBuilder.hpp"
#include "SafeExtractor.hpp"

#include <array>
#include <format>
#include <sys/stat.h>
#include <unistd.h>

namespace loaf {

    namespace {

        constexpr std::size_t kMaxStdoutBytes = 64ULL * 1024ULL * 1024ULL;
        constexpr std::size_t kMaxStderrBytes = 2ULL * 1024ULL * 1024ULL;

        bool                  looksLikePasswordError(std::string_view text) {
            const std::string low = toLowerCopy(text);
            return low.find("wrong password") != std::string::npos || low.find("enter password") != std::string::npos || low.find("cannot open encrypted") != std::string::npos ||
                low.find("password required") != std::string::npos || low.find("encrypted") != std::string::npos;
        }

        TResult<std::string> interpretAsyncToolResult(const SAsyncProcessResult& res) {
            if (res.failedToStart)
                return std::unexpected(SError{EErrorCode::MissingTool, res.errorString.empty() ? "failed to start archive tool" : res.errorString});
            if (res.outputOverflow)
                return std::unexpected(SError{EErrorCode::IoError, "archive tool output exceeded limit"});
            if (res.cancelled)
                return std::unexpected(SError{EErrorCode::Cancelled, "cancelled"});
            if (!res.ok) {
                const std::string combined = res.stderrText.empty() ? res.stdoutText : res.stderrText;
                if (looksLikePasswordError(combined) || looksLikePasswordError(res.stdoutText))
                    return std::unexpected(SError{EErrorCode::NeedPassword, combined});
                return std::unexpected(SError{EErrorCode::IoError, combined});
            }
            return res.stdoutText;
        }

        SAsyncProcessSpec makeArchiveSpec(archive::SToolCommand cmd, std::shared_ptr<std::atomic<bool>> cancelFlag, std::function<bool()> cancelCheck) {
            SAsyncProcessSpec spec;
            spec.program        = std::move(cmd.program);
            spec.args           = std::move(cmd.args);
            spec.workingDir     = std::move(cmd.workingDir);
            spec.stdinData      = std::move(cmd.stdinData);
            spec.detachSession  = true;
            spec.failOnOverflow = true;
            spec.maxOutputBytes = kMaxStdoutBytes;
            spec.maxStderrBytes = kMaxStderrBytes;
            spec.cancelFlag     = std::move(cancelFlag);
            spec.cancelCheck    = std::move(cancelCheck);
            return spec;
        }

        std::optional<std::string_view> stdinView(const std::optional<QByteArray>& bytes) {
            if (!bytes.has_value())
                return std::nullopt;
            return std::string_view(bytes->constData(), static_cast<std::size_t>(bytes->size()));
        }

    } // namespace

    std::optional<EArchiveKind> CArchiveService::kindOf(const std::filesystem::path& path) {
        struct SSuffixKind {
            std::string_view suffix;
            EArchiveKind     kind;
        };
        // Compound suffixes (.tar.*) must precede .tar so they match first.
        static constexpr std::array<SSuffixKind, 16> kSuffixes = {{
            {".tar.gz", EArchiveKind::TarGz},
            {".tgz", EArchiveKind::TarGz},
            {".tar.xz", EArchiveKind::TarXz},
            {".txz", EArchiveKind::TarXz},
            {".tar.bz2", EArchiveKind::TarBz2},
            {".tbz2", EArchiveKind::TarBz2},
            {".tar.zst", EArchiveKind::TarZst},
            {".tzst", EArchiveKind::TarZst},
            {".tar", EArchiveKind::Tar},
            {".zip", EArchiveKind::Zip},
            {".jar", EArchiveKind::Zip},
            {".apk", EArchiveKind::Zip},
            {".7z", EArchiveKind::SevenZip},
            {".rar", EArchiveKind::Rar},
            {".cpio", EArchiveKind::Cpio},
            {".iso", EArchiveKind::Iso},
        }};
        const std::string                            lower     = toLowerCopy(path.filename().string());
        for (const auto& entry : kSuffixes) {
            if (lower.ends_with(entry.suffix))
                return entry.kind;
        }
        return std::nullopt;
    }

    std::string CArchiveService::baseName(const std::filesystem::path& path) {
        const std::string                                name      = path.filename().string();
        const std::string                                lower     = toLowerCopy(name);
        static constexpr std::array<std::string_view, 4> kCompound = {".tar.gz", ".tar.xz", ".tar.zst", ".tar.bz2"};
        for (const auto ext : kCompound) {
            if (lower.ends_with(ext) && name.size() > ext.size())
                return name.substr(0, name.size() - ext.size());
        }
        const std::size_t dot = name.rfind('.');
        if (dot != std::string::npos && dot > 0)
            return name.substr(0, dot);
        return name;
    }

    std::optional<std::filesystem::path> CArchiveService::sevenZipBinary() {
        static constexpr std::array<std::string_view, 3> kNames = {"7zz", "7z", "7za"};
        return whichAny(kNames);
    }

    TResult<std::string> CArchiveService::runTool(const QString& program, const QStringList& args, const QString& workingDir, std::optional<std::string_view> stdinData,
                                                  std::function_ref<bool()> cancelled) {
        const auto res = runCaptureCancellable(SCancellableProcessSpec{
            .program        = program,
            .args           = args,
            .workingDir     = workingDir,
            .stdinData      = stdinData.has_value() ? std::optional<QByteArrayView>(QByteArrayView(stdinData->data(), static_cast<qsizetype>(stdinData->size()))) : std::nullopt,
            .startTimeoutMs = 5000,
            .newSession     = true,
            .maxStdoutBytes = kMaxStdoutBytes,
            .maxStderrBytes = kMaxStderrBytes,
            .isCancelled    = [&]() { return cancelled(); },
        });
        if (!res.started)
            return std::unexpected(SError{EErrorCode::MissingTool, res.stderrText});
        if (res.outputOverflow)
            return std::unexpected(SError{EErrorCode::IoError, "archive tool output exceeded limit"});
        if (res.cancelled)
            return std::unexpected(SError{EErrorCode::Cancelled, "cancelled"});
        if (!res.ok) {
            const std::string combined = res.stderrText.empty() ? res.stdoutText : res.stderrText;
            if (looksLikePasswordError(combined) || looksLikePasswordError(res.stdoutText))
                return std::unexpected(SError{EErrorCode::NeedPassword, combined});
            return std::unexpected(SError{EErrorCode::IoError, combined});
        }
        return res.stdoutText;
    }

    TResult<void> CArchiveService::compress(const std::filesystem::path& archivePath, std::span<const std::filesystem::path> sources, std::string_view format,
                                            std::string_view password, std::function_ref<bool()> cancelled) {
        const auto cmd = archive::buildCompressCommand(archivePath, sources, format, password);
        if (!cmd.has_value())
            return std::unexpected(cmd.error());
        const auto r = runTool(cmd->program, cmd->args, cmd->workingDir, stdinView(cmd->stdinData), cancelled);
        if (!r.has_value()) {
            std::error_code ec;
            std::filesystem::remove(archivePath, ec);
            return std::unexpected(r.error());
        }
        return {};
    }

    TResult<void> CArchiveService::extract(const std::filesystem::path& archivePath, const std::filesystem::path& destDir, std::string_view password,
                                           std::function_ref<bool()> cancelled) {
        const auto cmd = archive::buildExtractCommand(archivePath, destDir, password);
        if (!cmd.has_value())
            return std::unexpected(cmd.error());
        std::error_code ec;
        std::filesystem::create_directories(destDir, ec);
        if (ec)
            return std::unexpected(SError{EErrorCode::IoError, ec.message()});
        const auto r = runTool(cmd->program, cmd->args, cmd->workingDir, stdinView(cmd->stdinData), cancelled);
        if (!r.has_value())
            return std::unexpected(r.error());
        return {};
    }

    TResult<std::vector<SArchiveListEntry>> CArchiveService::list(const std::filesystem::path& archivePath, std::string_view password) {
        const auto cmd = archive::buildListCommand(archivePath, password);
        if (!cmd.has_value())
            return std::unexpected(cmd.error());
        auto       never = []() { return false; };
        const auto out   = runTool(cmd->program, cmd->args, cmd->workingDir, stdinView(cmd->stdinData), never);
        if (!out.has_value())
            return std::unexpected(out.error());
        return cmd->isTar ? withImpliedArchiveDirs(parseTarArchiveListing(*out)) : parse7zArchiveListing(*out);
    }

    TResult<std::filesystem::path> CArchiveService::extractMember(const std::filesystem::path& archivePath, std::string_view member, const std::filesystem::path& destDir,
                                                                  std::string_view password) {
        if (!archive::isSafeRelativeMember(member))
            return std::unexpected(SError{EErrorCode::InvalidArgument, "unsafe archive member path"});
        const auto kind = kindOf(archivePath);
        if (!kind.has_value())
            return std::unexpected(SError{EErrorCode::Unsupported, "not an archive"});

        std::error_code ec;
        std::filesystem::create_directories(destDir, ec);
        if (ec)
            return std::unexpected(SError{EErrorCode::IoError, ec.message()});
        const auto canonDest = std::filesystem::canonical(destDir, ec);
        if (ec)
            return std::unexpected(SError{EErrorCode::IoError, ec.message()});
        const QString qArchive = QString::fromStdString(archivePath.string());
        const QString qDest    = QString::fromStdString(destDir.string());
        auto          never    = []() { return false; };

        auto          verifyOutput = [&](const std::filesystem::path& outPath) -> TResult<std::filesystem::path> {
            struct stat st{};
            if (::lstat(outPath.c_str(), &st) != 0)
                return std::unexpected(SError{EErrorCode::NotFound, "extracted member not found"});
            if (S_ISLNK(st.st_mode))
                return std::unexpected(SError{EErrorCode::InvalidArgument, "archive member is a symlink"});
            std::error_code checkEc;
            const auto      canonOut = std::filesystem::canonical(outPath, checkEc);
            if (checkEc || !archive::isLexicallyInside(canonOut, canonDest))
                return std::unexpected(SError{EErrorCode::InvalidArgument, "extracted member escapes destination"});
            return outPath;
        };

        if (archive::isTarKind(*kind)) {
            const auto tarBin = which("tar");
            if (!tarBin.has_value())
                return std::unexpected(SError{EErrorCode::MissingTool, "tar"});
            for (const std::string& cand : {std::string(member), std::string("./") + std::string(member)}) {
                QStringList args;
                args << QStringLiteral("--force-local") << QStringLiteral("--no-same-owner") << QStringLiteral("--no-same-permissions");
                if (*kind == EArchiveKind::TarZst)
                    args << QStringLiteral("--zstd");
                args << QStringLiteral("-xf") << qArchive << QStringLiteral("-C") << qDest << QStringLiteral("--") << QString::fromStdString(cand);
                if (runTool(QString::fromStdString(tarBin->string()), args, {}, std::nullopt, never).has_value()) {
                    const auto verified = verifyOutput(destDir / member);
                    if (verified.has_value() || verified.error().code != EErrorCode::NotFound)
                        return verified;
                }
            }
            return std::unexpected(SError{EErrorCode::NotFound, "member not found in tar archive"});
        }

        if (const auto sz = sevenZipBinary(); sz.has_value()) {
            QStringList args;
            args << QStringLiteral("x") << QStringLiteral("-y") << QStringLiteral("-bd") << (QStringLiteral("-o") + qDest);
            const std::string stdinPw = password.empty() ? std::string("\n") : std::format("{}\n", password);
            args << QStringLiteral("--") << qArchive << QString::fromUtf8(member.data(), static_cast<qsizetype>(member.size()));
            const auto r = runTool(QString::fromStdString(sz->string()), args, {}, stdinPw, never);
            if (!r.has_value())
                return std::unexpected(r.error());
            return verifyOutput(destDir / member);
        }

        return std::unexpected(SError{EErrorCode::MissingTool, "7z"});
    }

    TResult<std::vector<std::filesystem::path>> CArchiveService::extractSafely(const std::filesystem::path& archivePath, const std::filesystem::path& targetDir, bool toFolder,
                                                                               std::string_view password, std::uint64_t opId, std::function_ref<bool()> cancelled) {
        const auto staging = targetDir / std::format(".loaf-extract-{}-{}", ::getpid(), opId);
        if (auto r = extract(archivePath, staging, password, cancelled); !r.has_value()) {
            (void)CFileOperationRunner::removeTree(staging);
            return std::unexpected(r.error());
        }
        return archive::finalizeExtractedStaging(archivePath, staging, targetDir, toFolder, baseName(archivePath));
    }

    void CArchiveService::startCompress(const std::filesystem::path& archivePath, std::vector<std::filesystem::path> sources, std::string format, std::string password,
                                        std::shared_ptr<std::atomic<bool>> cancelFlag, std::move_only_function<void(TResult<void>)> onFinished) {
        auto cmd = archive::buildCompressCommand(archivePath, sources, format, password);
        if (!cmd.has_value()) {
            if (onFinished)
                onFinished(std::unexpected(cmd.error()));
            return;
        }
        SAsyncProcessSpec spec = makeArchiveSpec(std::move(*cmd), std::move(cancelFlag), {});
        CAsyncProcess::start(std::move(spec), [archivePath, onFinished = std::move(onFinished)](SAsyncProcessResult res) mutable {
            const auto interpreted = interpretAsyncToolResult(res);
            if (!interpreted.has_value()) {
                std::error_code ec;
                std::filesystem::remove(archivePath, ec);
                if (onFinished)
                    onFinished(std::unexpected(interpreted.error()));
                return;
            }
            if (onFinished)
                onFinished({});
        });
    }

    void CArchiveService::startExtractSafely(const std::filesystem::path& archivePath, const std::filesystem::path& targetDir, bool toFolder, std::string password,
                                             std::uint64_t opId, std::shared_ptr<std::atomic<bool>> cancelFlag,
                                             std::move_only_function<void(TResult<std::vector<std::filesystem::path>>)> onFinished) {
        const auto staging = targetDir / std::format(".loaf-extract-{}-{}", ::getpid(), opId);
        auto       cmd     = archive::buildExtractCommand(archivePath, staging, password);
        if (!cmd.has_value()) {
            if (onFinished)
                onFinished(std::unexpected(cmd.error()));
            return;
        }
        std::error_code ec;
        std::filesystem::create_directories(staging, ec);
        if (ec) {
            if (onFinished)
                onFinished(std::unexpected(SError{EErrorCode::IoError, ec.message()}));
            return;
        }

        SAsyncProcessSpec spec = makeArchiveSpec(std::move(*cmd), std::move(cancelFlag), {});
        CAsyncProcess::start(std::move(spec), [archivePath, staging, targetDir, toFolder, onFinished = std::move(onFinished)](SAsyncProcessResult res) mutable {
            const auto interpreted = interpretAsyncToolResult(res);
            if (!interpreted.has_value()) {
                runBulk([staging, err = interpreted.error(), onFinished = std::move(onFinished)]() mutable {
                    (void)CFileOperationRunner::removeTree(staging);
                    if (onFinished)
                        onFinished(std::unexpected(std::move(err)));
                });
                return;
            }
            runBulk([archivePath, staging, targetDir, toFolder, onFinished = std::move(onFinished)]() mutable {
                auto placed = archive::finalizeExtractedStaging(archivePath, staging, targetDir, toFolder, baseName(archivePath));
                if (onFinished)
                    onFinished(std::move(placed));
            });
        });
    }

    void CArchiveService::startList(const std::filesystem::path& archivePath, std::string password, std::function<bool()> cancelled,
                                    std::move_only_function<void(TResult<std::vector<SArchiveListEntry>>)> onFinished) {
        auto cmd = archive::buildListCommand(archivePath, password);
        if (!cmd.has_value()) {
            if (onFinished)
                onFinished(std::unexpected(cmd.error()));
            return;
        }
        const bool        isTar = cmd->isTar;
        SAsyncProcessSpec spec  = makeArchiveSpec(std::move(*cmd), {}, std::move(cancelled));
        CAsyncProcess::start(std::move(spec), [isTar, onFinished = std::move(onFinished)](SAsyncProcessResult res) mutable {
            const auto interpreted = interpretAsyncToolResult(res);
            if (!interpreted.has_value()) {
                if (onFinished)
                    onFinished(std::unexpected(interpreted.error()));
                return;
            }
            if (onFinished)
                onFinished(isTar ? withImpliedArchiveDirs(parseTarArchiveListing(*interpreted)) : parse7zArchiveListing(*interpreted));
        });
    }

    std::vector<SArchiveListEntry> CArchiveService::parseTarListing(std::string_view output) {
        return parseTarArchiveListing(output);
    }

} // namespace loaf
