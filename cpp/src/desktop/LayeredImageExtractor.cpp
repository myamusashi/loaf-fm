#include "LayeredImageExtractor.hpp"

#include "../core/Util.hpp"
#include "../fs/archive/ArchiveService.hpp"
#include "../fs/file/FileClassifier.hpp"
#include "FfmpegThumbnailRenderer.hpp"

#include "qbuffer.h"
#include "qfileinfo.h"
#include "qimagereader.h"
#include "qprocess.h"
#include "qtemporarydir.h"

#include <array>
#include <chrono>
#include <format>
#include <system_error>
#include <unistd.h>
#include <utility>

namespace loaf {

    namespace {

        constexpr int kMaxLayeredEdge = 2048;

        std::string   hexEncodePath(std::string_view path) {
            static constexpr char kHex[] = "0123456789abcdef";
            std::string           out;
            out.reserve(path.size() * 2);
            for (const char raw : path) {
                const auto c = static_cast<unsigned char>(raw);
                out.push_back(kHex[(c >> 4U) & 0x0FU]);
                out.push_back(kHex[c & 0x0FU]);
            }
            return out;
        }

        bool isStopped(const std::atomic<bool>& cancelled, std::stop_token stopToken) noexcept {
            return cancelled.load(std::memory_order_relaxed) || stopToken.stop_requested();
        }

        QImage decodeImageBytes(const QByteArray& bytes, int targetSize) {
            if (bytes.isEmpty())
                return {};
            QByteArray copy = bytes;
            QBuffer    buffer(&copy);
            if (!buffer.open(QIODevice::ReadOnly))
                return {};
            QImageReader reader(&buffer);
            reader.setAutoTransform(true);
            const QSize full = reader.size();
            const int   cap  = targetSize > 0 ? std::min(targetSize, kMaxLayeredEdge) : kMaxLayeredEdge;
            if (full.isValid() && (full.width() > cap || full.height() > cap))
                reader.setScaledSize(full.scaled(cap, cap, Qt::KeepAspectRatio));
            QImage img = reader.read();
            if (!img.isNull() && (img.width() > cap || img.height() > cap))
                img = img.scaled(cap, cap, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            return img;
        }

        QByteArray runCaptureStdout(const QString& program, const QStringList& args, int timeoutMs, const std::atomic<bool>& cancelled, std::stop_token stopToken) {
            QProcess proc;
            proc.setProgram(program);
            proc.setArguments(args);
            proc.setStandardErrorFile(QProcess::nullDevice());
            proc.start();
            if (!proc.waitForStarted(3000))
                return {};
            for (int waited = 0; waited < timeoutMs; waited += 50) {
                if (proc.waitForFinished(50))
                    break;
                if (isStopped(cancelled, stopToken)) {
                    proc.kill();
                    proc.waitForFinished(1000);
                    return {};
                }
            }
            if (proc.state() != QProcess::NotRunning) {
                proc.kill();
                proc.waitForFinished(1000);
                return {};
            }
            if (proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0)
                return {};
            return proc.readAllStandardOutput();
        }

        bool runToolToFile(const QString& program, const QStringList& args, int timeoutMs, const std::atomic<bool>& cancelled, std::stop_token stopToken) {
            QProcess proc;
            proc.setProgram(program);
            proc.setArguments(args);
            proc.setStandardOutputFile(QProcess::nullDevice());
            proc.setStandardErrorFile(QProcess::nullDevice());
            proc.start();
            if (!proc.waitForStarted(3000))
                return false;
            for (int waited = 0; waited < timeoutMs; waited += 50) {
                if (proc.waitForFinished(50))
                    break;
                if (isStopped(cancelled, stopToken)) {
                    proc.kill();
                    proc.waitForFinished(1000);
                    return false;
                }
            }
            if (proc.state() != QProcess::NotRunning) {
                proc.kill();
                proc.waitForFinished(1000);
                return false;
            }
            return proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0;
        }

        QImage extractZipEmbeddedPreview(const std::filesystem::path& path, int targetSize, const std::atomic<bool>& cancelled, std::stop_token stopToken) {
            const QString pathStr = QString::fromStdString(path.string());
            struct SToolSpec {
                QString     program;
                QStringList prefixArgs;
            };
            std::vector<SToolSpec> tools;
            if (const auto sz = CArchiveService::sevenZipBinary())
                tools.push_back({QString::fromStdString(sz->string()), {QStringLiteral("e"), QStringLiteral("-so"), QStringLiteral("-bd"), QStringLiteral("-y"), pathStr}});
            if (const auto uz = which("unzip"))
                tools.push_back({QString::fromStdString(uz->string()), {QStringLiteral("-p"), pathStr}});
            if (const auto bt = which("bsdtar"))
                tools.push_back({QString::fromStdString(bt->string()), {QStringLiteral("-xOf"), pathStr}});

            static constexpr std::array<QLatin1StringView, 2> kMembers = {QLatin1StringView("mergedimage.png"), QLatin1StringView("preview.png")};
            for (const QLatin1StringView member : kMembers) {
                for (const SToolSpec& tool : tools) {
                    if (isStopped(cancelled, stopToken))
                        return {};
                    QStringList args = tool.prefixArgs;
                    args.append(QString(member));
                    const QByteArray bytes = runCaptureStdout(tool.program, args, 10000, cancelled, stopToken);
                    if (bytes.isEmpty())
                        continue;
                    QImage img = decodeImageBytes(bytes, targetSize);
                    if (!img.isNull())
                        return img;
                }
            }
            return {};
        }

        QImage extractRenderBasedPreview(const std::filesystem::path& path, std::string_view ext, int targetSize, const std::atomic<bool>& cancelled, std::stop_token stopToken) {
            const QString pathStr = QString::fromStdString(path.string());
            const int     cap     = targetSize > 0 ? std::min(targetSize, kMaxLayeredEdge) : kMaxLayeredEdge;

            // FFmpeg libavformat/libavcodec natively decodes Adobe PSD files in-process.
            if (ext == "psd") {
                static const CFfmpegThumbnailRenderer ffmpeg;
                auto                                  rendered = ffmpeg.render(pathStr, cap, std::chrono::milliseconds(10000), cancelled, stopToken);
                if (rendered.status == EThumbnailRenderStatus::Ok && !rendered.image.isNull())
                    return rendered.image;
                if (isStopped(cancelled, stopToken))
                    return {};
            }

            // Optional external host fallback for XCF, Affinity, Clip Studio, Paint.NET, PSB.
            QTemporaryDir tmp;
            if (!tmp.isValid())
                return {};
            const QString                                    outPath = tmp.filePath(QStringLiteral("preview.png"));
            static constexpr std::array<std::string_view, 2> kTools  = {"magick", "convert"};
            for (const std::string_view toolName : kTools) {
                if (isStopped(cancelled, stopToken))
                    return {};
                const auto bin = which(toolName);
                if (!bin)
                    continue;
                const QStringList args = {pathStr + QStringLiteral("[0]"), QStringLiteral("-flatten"), outPath};
                if (runToolToFile(QString::fromStdString(bin->string()), args, 15000, cancelled, stopToken)) {
                    QImageReader reader(outPath);
                    reader.setAutoTransform(true);
                    const QSize full = reader.size();
                    if (full.isValid() && (full.width() > cap || full.height() > cap))
                        reader.setScaledSize(full.scaled(cap, cap, Qt::KeepAspectRatio));
                    QImage img = reader.read();
                    if (!img.isNull())
                        return img;
                }
            }
            return {};
        }

    } // namespace

    bool CLayeredImageExtractor::isZipBasedExt(std::string_view ext) noexcept {
        return ext == "kra" || ext == "krz" || ext == "ora";
    }

    bool CLayeredImageExtractor::isRenderBasedExt(std::string_view ext) noexcept {
        return ext == "psd" || ext == "psb" || ext == "xcf" || ext == "afphoto" || ext == "afdesign" || ext == "afpub" || ext == "clip" || ext == "pdn";
    }

    bool CLayeredImageExtractor::isLayeredExt(std::string_view ext) noexcept {
        return isZipBasedExt(ext) || isRenderBasedExt(ext);
    }

    QImage CLayeredImageExtractor::extractImage(const std::filesystem::path& path, int targetSize, const std::atomic<bool>& cancelled, std::stop_token stopToken) {
        const std::string ext = CFileClassifier::extension(path.filename().string());
        if (isZipBasedExt(ext))
            return extractZipEmbeddedPreview(path, targetSize, cancelled, stopToken);
        if (isRenderBasedExt(ext))
            return extractRenderBasedPreview(path, ext, targetSize, cancelled, stopToken);
        return {};
    }

    std::optional<std::string> CLayeredImageExtractor::extractToCacheFile(const std::filesystem::path& path, std::int64_t mtime) {
        const std::string ext = CFileClassifier::extension(path.filename().string());
        if (!isLayeredExt(ext))
            return std::nullopt;

        std::error_code             ec;
        const std::filesystem::path dir = std::filesystem::temp_directory_path(ec) / "loaf-quicklook";
        if (ec)
            return std::nullopt;
        std::filesystem::create_directories(dir, ec);
        if (ec)
            return std::nullopt;

        const std::string           base = std::format("{}-{}", hexEncodePath(path.string()), mtime);
        const std::filesystem::path out  = dir / (base + ".png");
        if (std::filesystem::exists(out, ec) && !ec)
            return out.string();

        const std::atomic<bool> neverCancelled{false};
        const QImage            img = extractImage(path, kMaxLayeredEdge, neverCancelled);
        if (img.isNull())
            return std::nullopt;

        const std::filesystem::path tmpOut = dir / std::format("{}.tmp.{}.png", base, static_cast<long long>(::getpid()));
        if (!img.save(QString::fromStdString(tmpOut.string()), "PNG")) {
            std::filesystem::remove(tmpOut, ec);
            return std::nullopt;
        }
        std::filesystem::rename(tmpOut, out, ec);
        if (ec) {
            std::filesystem::remove(tmpOut, ec);
            if (std::filesystem::exists(out, ec) && !ec)
                return out.string();
            return std::nullopt;
        }
        return out.string();
    }

    bool CLayeredImageThumbnailRenderer::supportsMime(const QString& mimeType) const {
        (void)mimeType;
        return false;
    }

    bool CLayeredImageThumbnailRenderer::supportsPath(const QString& filePath) {
        const std::string ext = CFileClassifier::extension(QFileInfo(filePath).fileName().toStdString());
        return CLayeredImageExtractor::isLayeredExt(ext);
    }

    SThumbnailRenderResult CLayeredImageThumbnailRenderer::render(const QString& filePath, int targetSize, std::chrono::milliseconds timeout, const std::atomic<bool>& cancelled,
                                                                  std::stop_token stopToken) const {
        (void)timeout;
        if (isStopped(cancelled, stopToken))
            return {EThumbnailRenderStatus::Cancelled, {}};
        if (targetSize <= 0)
            return {EThumbnailRenderStatus::Failed, {}};
        QImage img = CLayeredImageExtractor::extractImage(std::filesystem::path(filePath.toStdString()), targetSize, cancelled, stopToken);
        if (isStopped(cancelled, stopToken))
            return {EThumbnailRenderStatus::Cancelled, {}};
        if (img.isNull())
            return {EThumbnailRenderStatus::Failed, {}};
        return {EThumbnailRenderStatus::Ok, std::move(img)};
    }

} // namespace loaf
