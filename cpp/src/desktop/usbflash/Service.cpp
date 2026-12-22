#include "Service.hpp"

#include "../../core/Message.hpp"
#include "../../utils/ScopedFd.hpp"
#include "../../core/Util.hpp"

#include "qcryptographichash.h"
#include "qprocess.h"

#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstring>
#include <memory>
#include <optional>
#include <span>
#include <system_error>
#include <vector>

namespace loaf {
    namespace {

        constexpr std::size_t kChunkBytes        = 1U * 1024U * 1024U;
        constexpr std::size_t kSyncIntervalBytes = 4U * 1024U * 1024U;
        constexpr std::size_t kMaxStderrBytes    = 4096U;
        constexpr auto        kProgressInterval  = std::chrono::milliseconds(150);

        bool                  isCancelled(const std::shared_ptr<std::atomic<bool>>& cancelFlag) {
            return (cancelFlag && cancelFlag->load(std::memory_order_relaxed)) || workerStopRequested();
        }

        SError makeCancelledError() {
            return {EErrorCode::Cancelled, SMessage::key(EMessageKey::OutcomeUsbFlashCancelled).toJsonString()};
        }

        SError makeWriteErrnoError(int errNo) {
            return SError::io(SMessage::key(EMessageKey::FlashErrorWriteFailed).text(std::generic_category().message(errNo)).toJsonString());
        }

        QStringList decompressorArgs(EImageCompression compression, const std::string& imagePath) {
            QStringList args;
            args << QStringLiteral("-dc");
            if (compression == EImageCompression::Zstd)
                args << QStringLiteral("--no-progress");
            args << QStringLiteral("--") << QString::fromStdString(imagePath);
            return args;
        }

        // RAII streaming reader supporting either direct POSIX reads or on-the-fly CLI decompression.
        class CImageStreamReader {
          public:
            CImageStreamReader() = default;
            ~CImageStreamReader() {
                close();
            }

            CImageStreamReader(const CImageStreamReader&)            = delete;
            CImageStreamReader& operator=(const CImageStreamReader&) = delete;

            TResult<void>       open(const SFlashImageInfo& info) {
                if (info.compression == EImageCompression::None) {
                    mFd.reset(::open(info.path.c_str(), O_RDONLY | O_CLOEXEC));
                    if (!mFd.isValid())
                        return std::unexpected(SError::notFound(SMessage::key(EMessageKey::FlashErrorImageNotFound).toJsonString()));
                    (void)::posix_fadvise(mFd.get(), 0, 0, POSIX_FADV_SEQUENTIAL);
                    return {};
                }
                if (!info.toolAvailable || info.toolPath.empty())
                    return std::unexpected(SError{EErrorCode::MissingTool, SMessage::key(EMessageKey::FlashErrorMissingTool).text(info.toolName).toJsonString()});

                mProcess.emplace();
                mProcess->setProgram(QString::fromStdString(info.toolPath));
                mProcess->setArguments(decompressorArgs(info.compression, info.path));
                mProcess->setProcessChannelMode(QProcess::SeparateChannels);
                mProcess->start(QProcess::ReadOnly);
                if (!mProcess->waitForStarted(5000)) {
                    const std::string err = mProcess->errorString().toStdString();
                    mProcess.reset();
                    return std::unexpected(SError::io(SMessage::key(EMessageKey::FlashErrorDecompressFailed).text(err).toJsonString()));
                }
                return {};
            }

            TResult<std::size_t> readChunk(std::span<std::byte> buffer, const std::shared_ptr<std::atomic<bool>>& cancelFlag) {
                if (mFd.isValid()) {
                    for (;;) {
                        if (isCancelled(cancelFlag))
                            return std::unexpected(makeCancelledError());
                        const ssize_t n = ::read(mFd.get(), buffer.data(), buffer.size());
                        if (n >= 0)
                            return static_cast<std::size_t>(n);
                        if (errno == EINTR)
                            continue;
                        return std::unexpected(makeWriteErrnoError(errno));
                    }
                }
                if (!mProcess)
                    return std::size_t{0};

                for (;;) {
                    if (isCancelled(cancelFlag))
                        return std::unexpected(makeCancelledError());
                    drainStderr();
                    if (mProcess->bytesAvailable() > 0) {
                        const qint64 n = mProcess->read(reinterpret_cast<char*>(buffer.data()), static_cast<qint64>(buffer.size()));
                        if (n > 0)
                            return static_cast<std::size_t>(n);
                        if (n < 0)
                            return std::unexpected(SError::io(SMessage::key(EMessageKey::FlashErrorDecompressFailed).text(mProcess->errorString().toStdString()).toJsonString()));
                    }

                    if (mProcess->state() == QProcess::NotRunning) {
                        drainStderr();
                        if (mProcess->bytesAvailable() > 0)
                            continue;
                        if (mProcess->exitStatus() != QProcess::NormalExit || mProcess->exitCode() != 0) {
                            std::string detail = trimCopy(mStderr);
                            if (detail.empty())
                                detail = mProcess->errorString().toStdString();
                            return std::unexpected(SError::io(SMessage::key(EMessageKey::FlashErrorDecompressFailed).text(detail).toJsonString()));
                        }
                        return std::size_t{0};
                    }
                    yieldToInteractive();
                    (void)mProcess->waitForReadyRead(100);
                }
            }

            void close() {
                mFd.reset();
                if (mProcess) {
                    if (mProcess->state() != QProcess::NotRunning) {
                        mProcess->terminate();
                        if (!mProcess->waitForFinished(500)) {
                            mProcess->kill();
                            (void)mProcess->waitForFinished(2000);
                        }
                    }
                    mProcess.reset();
                }
            }

          private:
            void drainStderr() {
                if (!mProcess)
                    return;
                const QByteArray chunk = mProcess->readAllStandardError();
                if (!chunk.isEmpty() && mStderr.size() < kMaxStderrBytes) {
                    const std::size_t take = std::min<std::size_t>(static_cast<std::size_t>(chunk.size()), kMaxStderrBytes - mStderr.size());
                    mStderr.append(chunk.constData(), take);
                }
            }

            CScopedFd               mFd;
            std::optional<QProcess> mProcess;
            std::string             mStderr;
        };

        TResult<void> writeAll(int fd, std::span<const std::byte> data, const std::shared_ptr<std::atomic<bool>>& cancelFlag) {
            std::size_t written = 0;
            while (written < data.size()) {
                if (isCancelled(cancelFlag))
                    return std::unexpected(makeCancelledError());
                const ssize_t n = ::write(fd, data.data() + written, data.size() - written);
                if (n > 0) {
                    written += static_cast<std::size_t>(n);
                    continue;
                }
                if (n < 0 && errno == EINTR)
                    continue;
                return std::unexpected(makeWriteErrnoError(n < 0 ? errno : EIO));
            }
            return {};
        }

        TResult<std::size_t> readUpTo(int fd, std::span<std::byte> data, const std::shared_ptr<std::atomic<bool>>& cancelFlag) {
            std::size_t total = 0;
            while (total < data.size()) {
                if (isCancelled(cancelFlag))
                    return std::unexpected(makeCancelledError());
                const ssize_t n = ::read(fd, data.data() + total, data.size() - total);
                if (n > 0) {
                    total += static_cast<std::size_t>(n);
                    continue;
                }
                if (n == 0)
                    break;
                if (errno == EINTR)
                    continue;
                return std::unexpected(makeWriteErrnoError(errno));
            }
            return total;
        }

        void emitProgress(const CUsbFlashService::TProgressFn& onProgress, EFlashPhase phase, std::uint64_t done, std::uint64_t total,
                          std::chrono::steady_clock::time_point phaseStart) {
            if (!onProgress)
                return;
            const auto   now   = std::chrono::steady_clock::now();
            const double secs  = std::chrono::duration<double>(now - phaseStart).count();
            const double speed = secs > 0.05 ? static_cast<double>(done) / secs : 0.0;
            const double prog  = total > 0 ? std::clamp(static_cast<double>(done) / static_cast<double>(total), 0.0, 1.0) : -1.0;
            const double eta   = (total > done && speed > 1.0) ? static_cast<double>(total - done) / speed : -1.0;
            onProgress(SFlashProgress{
                .phase            = phase,
                .progress         = prog,
                .bytesDone        = done,
                .bytesTotal       = total,
                .speedBytesPerSec = speed,
                .etaSeconds       = eta,
            });
        }

        struct SFlashJobState {
            SFlashRequest                      request;
            SFlashImageInfo                    imageInfo;
            SFlashTarget                       target;
            std::shared_ptr<std::atomic<bool>> cancelFlag;
            CUsbFlashService::TProgressFn      onProgress;
            CUsbFlashService::TFinishedFn      onFinished;
            std::size_t                        unmountIdx = 0;
            std::size_t                        lockIdx    = 0;
        };

        void finishJob(const std::shared_ptr<SFlashJobState>& state, TResult<SFlashOutcome> res) {
            if (state && state->onFinished)
                state->onFinished(std::move(res));
        }

        void reportPhase(const std::shared_ptr<SFlashJobState>& state, EFlashPhase phase) {
            if (state && state->onProgress)
                state->onProgress(SFlashProgress{.phase = phase, .progress = -1.0});
        }

        void beginWriteStage(std::shared_ptr<SFlashJobState> state, CScopedFd destFd) {
            runBulk([state = std::move(state), destFd = std::move(destFd)]() mutable {
                auto result = CUsbFlashService::flashToFd(state->request, destFd.get(), state->target.sizeBytes, state->cancelFlag, state->onProgress);
                // Close the exclusive block FD before ejecting or letting udev re-probe partitions.
                destFd.reset();

                if (!result.has_value()) {
                    finishJob(state, std::unexpected(result.error()));
                    return;
                }
                if (state->request.ejectAfter && state->target.canEject) {
                    reportPhase(state, EFlashPhase::Ejecting);
                    std::string device = state->target.device;
                    CUdisksClient::startPowerOff(std::move(device), [state = std::move(state), outcome = std::move(*result)](TResult<void> ejectRes) mutable {
                        if (ejectRes.has_value()) {
                            outcome.ejected = true;
                        } else {
                            outcome.warningJson = ejectRes.error().message;
                        }
                        finishJob(state, std::move(outcome));
                    });
                    return;
                }
                finishJob(state, std::move(*result));
            });
        }

        void advancePrepStages(std::shared_ptr<SFlashJobState> state) {
            if (!state)
                return;
            if (isCancelled(state->cancelFlag)) {
                finishJob(state, std::unexpected(makeCancelledError()));
                return;
            }
            if (state->unmountIdx < state->target.unmountDevices.size()) {
                if (state->unmountIdx == 0)
                    reportPhase(state, EFlashPhase::Unmounting);
                std::string dev = state->target.unmountDevices[state->unmountIdx++];
                CUdisksClient::startUnmount(std::move(dev), [state = std::move(state)](TResult<void> res) mutable {
                    if (!res.has_value()) {
                        finishJob(state, std::unexpected(res.error()));
                        return;
                    }
                    advancePrepStages(std::move(state));
                });
                return;
            }
            if (state->lockIdx < state->target.lockDevices.size()) {
                if (state->lockIdx == 0 && state->target.unmountDevices.empty())
                    reportPhase(state, EFlashPhase::Unmounting);
                std::string dev = state->target.lockDevices[state->lockIdx++];
                CUdisksClient::startLock(std::move(dev), [state = std::move(state)](TResult<void> res) mutable {
                    if (!res.has_value()) {
                        finishJob(state, std::unexpected(res.error()));
                        return;
                    }
                    advancePrepStages(std::move(state));
                });
                return;
            }
            reportPhase(state, EFlashPhase::Authorizing);
            const std::string openMode = state->request.verify ? "rw" : "w";
            std::string       dev      = state->target.device;
            CUdisksClient::startOpenDevice(std::move(dev), openMode, O_EXCL | O_CLOEXEC, [state = std::move(state)](TResult<CScopedFd> fdRes) mutable {
                if (!fdRes.has_value()) {
                    finishJob(state, std::unexpected(fdRes.error()));
                    return;
                }
                if (isCancelled(state->cancelFlag)) {
                    finishJob(state, std::unexpected(makeCancelledError()));
                    return;
                }
                beginWriteStage(std::move(state), std::move(*fdRes));
            });
        }

    } // namespace

    TResult<SFlashOutcome> CUsbFlashService::flashToFd(const SFlashRequest& request, int destFd, std::uint64_t targetSizeBytes,
                                                       const std::shared_ptr<std::atomic<bool>>& cancelFlag, const TProgressFn& onProgress) {
        if (destFd < 0 || targetSizeBytes == 0)
            return std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::DriveErrorBlockOnly).toJsonString()));

        const SFlashImageInfo info = probeImage(request.imagePath);
        if (!info.valid) {
            const EErrorCode code = !info.toolAvailable ? EErrorCode::MissingTool : EErrorCode::NotFound;
            return std::unexpected(SError{code, info.errorJson});
        }
        if (info.uncompressedSize.has_value() && *info.uncompressedSize > targetSizeBytes) {
            return std::unexpected(SError::invalidArgument(
                SMessage::key(EMessageKey::FlashErrorImageTooLarge).text(formatSize(*info.uncompressedSize)).text(formatSize(targetSizeBytes)).toJsonString()));
        }

        CImageStreamReader reader;
        if (const auto openRes = reader.open(info); !openRes.has_value())
            return std::unexpected(openRes.error());

        const std::uint64_t    expectedTotal = info.uncompressedSize.value_or(0);
        const auto             writeStart    = std::chrono::steady_clock::now();
        auto                   lastReport    = writeStart;
        std::vector<std::byte> buffer(kChunkBytes);
        QCryptographicHash     writeHash(QCryptographicHash::Sha256);
        std::uint64_t          bytesWritten   = 0;
        std::size_t            bytesSinceSync = 0;

        emitProgress(onProgress, EFlashPhase::Writing, 0, expectedTotal, writeStart);

        for (;;) {
            if (isCancelled(cancelFlag))
                return std::unexpected(makeCancelledError());
            const auto readRes = reader.readChunk(buffer, cancelFlag);
            if (!readRes.has_value())
                return std::unexpected(readRes.error());
            const std::size_t n = *readRes;
            if (n == 0)
                break;

            if (bytesWritten + static_cast<std::uint64_t>(n) > targetSizeBytes) {
                return std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::FlashErrorImageTooLarge)
                                                                   .text(formatSize(bytesWritten + static_cast<std::uint64_t>(n)))
                                                                   .text(formatSize(targetSizeBytes))
                                                                   .toJsonString()));
            }
            if (request.verify)
                writeHash.addData(QByteArrayView(reinterpret_cast<const char*>(buffer.data()), static_cast<qsizetype>(n)));
            if (const auto wRes = writeAll(destFd, std::span<const std::byte>(buffer.data(), n), cancelFlag); !wRes.has_value())
                return std::unexpected(wRes.error());

            bytesWritten += static_cast<std::uint64_t>(n);
            bytesSinceSync += n;
            if (bytesSinceSync >= kSyncIntervalBytes) {
                if (::fdatasync(destFd) != 0 && errno != EINVAL)
                    return std::unexpected(makeWriteErrnoError(errno));
                bytesSinceSync = 0;
            }

            const auto now = std::chrono::steady_clock::now();
            if (now - lastReport >= kProgressInterval) {
                lastReport = now;
                emitProgress(onProgress, EFlashPhase::Writing, bytesWritten, expectedTotal, writeStart);
            }
            yieldToInteractive();
        }
        reader.close();

        if (bytesWritten == 0)
            return std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::FlashErrorEmptyImage).toJsonString()));

        emitProgress(onProgress, EFlashPhase::Syncing, bytesWritten, bytesWritten, writeStart);
        if (::fsync(destFd) != 0 && errno != EINVAL)
            return std::unexpected(makeWriteErrnoError(errno));
        (void)::posix_fadvise(destFd, 0, 0, POSIX_FADV_DONTNEED);

        SFlashOutcome outcome;
        outcome.bytesWritten = bytesWritten;

        if (request.verify) {
            if (::lseek(destFd, 0, SEEK_SET) < 0)
                return std::unexpected(makeWriteErrnoError(errno));

            const auto         verifyStart  = std::chrono::steady_clock::now();
            auto               verifyReport = verifyStart;
            QCryptographicHash verifyHash(QCryptographicHash::Sha256);
            std::uint64_t      remaining = bytesWritten;
            std::uint64_t      verified  = 0;

            emitProgress(onProgress, EFlashPhase::Verifying, 0, bytesWritten, verifyStart);

            while (remaining > 0) {
                if (isCancelled(cancelFlag))
                    return std::unexpected(makeCancelledError());
                const std::size_t toRead = static_cast<std::size_t>(std::min<std::uint64_t>(remaining, buffer.size()));
                const auto        rRes   = readUpTo(destFd, std::span<std::byte>(buffer.data(), toRead), cancelFlag);
                if (!rRes.has_value())
                    return std::unexpected(rRes.error());
                if (*rRes != toRead)
                    return std::unexpected(SError::io(SMessage::key(EMessageKey::FlashErrorVerifyMismatch).toJsonString()));

                verifyHash.addData(QByteArrayView(reinterpret_cast<const char*>(buffer.data()), static_cast<qsizetype>(toRead)));
                verified += static_cast<std::uint64_t>(toRead);
                remaining -= static_cast<std::uint64_t>(toRead);

                const auto now = std::chrono::steady_clock::now();
                if (now - verifyReport >= kProgressInterval) {
                    verifyReport = now;
                    emitProgress(onProgress, EFlashPhase::Verifying, verified, bytesWritten, verifyStart);
                }
                yieldToInteractive();
            }

            if (verifyHash.result() != writeHash.result())
                return std::unexpected(SError::io(SMessage::key(EMessageKey::FlashErrorVerifyMismatch).toJsonString()));

            outcome.verified  = true;
            outcome.sha256Hex = verifyHash.result().toHex().toStdString();
        }
        return outcome;
    }

    void CUsbFlashService::startFlash(SFlashRequest request, std::shared_ptr<std::atomic<bool>> cancelFlag, TProgressFn onProgress, TFinishedFn onFinished) {
        auto state        = std::make_shared<SFlashJobState>();
        state->request    = std::move(request);
        state->cancelFlag = std::move(cancelFlag);
        state->onProgress = std::move(onProgress);
        state->onFinished = std::move(onFinished);
        reportPhase(state, EFlashPhase::Preparing);

        runInteractive([state = std::move(state)]() mutable {
            if (isCancelled(state->cancelFlag)) {
                finishJob(state, std::unexpected(makeCancelledError()));
                return;
            }
            state->imageInfo = probeImage(state->request.imagePath);
            if (!state->imageInfo.valid) {
                const EErrorCode code = !state->imageInfo.toolAvailable ? EErrorCode::MissingTool : EErrorCode::NotFound;
                finishJob(state, std::unexpected(SError{code, state->imageInfo.errorJson}));
                return;
            }

            // Re-query UDisks2 right before touching the device to prevent TOCTOU races.
            CUdisksClient::startListObjects([state = std::move(state)](TResult<SUdisksSnapshot> snapRes) mutable {
                if (!snapRes.has_value()) {
                    finishJob(state, std::unexpected(snapRes.error()));
                    return;
                }
                const auto targets = listFlashTargets(*snapRes);
                const auto it      = std::ranges::find_if(targets, [&](const SFlashTarget& t) { return t.device == state->request.targetDevice; });
                if (it == targets.end()) {
                    const bool isReadOnly = std::ranges::any_of(snapRes->blocks, [&](const SUdisksBlock& b) { return b.device == state->request.targetDevice && b.readOnly; });
                    const auto key        = isReadOnly ? EMessageKey::FlashErrorReadOnly : EMessageKey::FlashErrorNotRemovable;
                    finishJob(state, std::unexpected(SError::invalidArgument(SMessage::key(key).toJsonString())));
                    return;
                }
                state->target = *it;
                if (state->imageInfo.uncompressedSize.has_value() && *state->imageInfo.uncompressedSize > state->target.sizeBytes) {
                    finishJob(state,
                              std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::FlashErrorImageTooLarge)
                                                                          .text(formatSize(*state->imageInfo.uncompressedSize))
                                                                          .text(formatSize(state->target.sizeBytes))
                                                                          .toJsonString())));
                    return;
                }
                advancePrepStages(std::move(state));
            });
        });
    }

} // namespace loaf
