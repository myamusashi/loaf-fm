#include "thumbnail_png_codec.hpp"

#include "qbytearray.h"
#include "qfile.h"
#include "qimagereader.h"
#include "qsize.h"

#include <png.h>

#include <algorithm>
#include <csetjmp>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string_view>
#include <vector>

namespace loaf {
    namespace {

        struct SFileCloser {
            void operator()(std::FILE* file) const noexcept {
                if (file != nullptr)
                    (void)std::fclose(file);
            }
        };

        using CScopedFile = std::unique_ptr<std::FILE, SFileCloser>;

        class CPngReadGuard {
          public:
            CPngReadGuard() : mPng(png_create_read_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr)) {
                if (mPng != nullptr)
                    mInfo = png_create_info_struct(mPng);
            }

            ~CPngReadGuard() {
                if (mPng != nullptr)
                    png_destroy_read_struct(&mPng, mInfo != nullptr ? &mInfo : nullptr, nullptr);
            }

            CPngReadGuard(const CPngReadGuard&)                = delete;
            CPngReadGuard&     operator=(const CPngReadGuard&) = delete;

            [[nodiscard]] bool isValid() const noexcept {
                return mPng != nullptr && mInfo != nullptr;
            }

            [[nodiscard]] png_structp png() const noexcept {
                return mPng;
            }

            [[nodiscard]] png_infop info() const noexcept {
                return mInfo;
            }

          private:
            png_structp mPng  = nullptr;
            png_infop   mInfo = nullptr;
        };

        void configureRgbaTransforms(png_structp pngPtr, png_infop infoPtr, int colorType, int bitDepth) {
            if (bitDepth == 16)
                png_set_strip_16(pngPtr);
            if (colorType == PNG_COLOR_TYPE_PALETTE)
                png_set_palette_to_rgb(pngPtr);
            if (colorType == PNG_COLOR_TYPE_GRAY && bitDepth < 8)
                png_set_expand_gray_1_2_4_to_8(pngPtr);
            if (png_get_valid(pngPtr, infoPtr, PNG_INFO_tRNS) != 0)
                png_set_tRNS_to_alpha(pngPtr);
            if (colorType == PNG_COLOR_TYPE_GRAY || colorType == PNG_COLOR_TYPE_GRAY_ALPHA)
                png_set_gray_to_rgb(pngPtr);
            if (colorType == PNG_COLOR_TYPE_RGB || colorType == PNG_COLOR_TYPE_GRAY || colorType == PNG_COLOR_TYPE_PALETTE)
                png_set_filler(pngPtr, 0xFF, PNG_FILLER_AFTER);
            png_read_update_info(pngPtr, infoPtr);
        }

        struct SPngStreamState {
            std::vector<png_byte>      rowBuffer;
            std::vector<std::uint16_t> xMap;
            std::vector<std::uint64_t> accumBuffer;
            std::vector<std::uint32_t> countBuffer;
            std::uint32_t              srcWidth  = 0;
            std::uint32_t              srcHeight = 0;
            int                        dstWidth  = 0;
            int                        dstHeight = 0;
            bool                       ok        = false;
            bool                       cancelled = false;
        };

        // Keep C++ objects with destructors in caller-owned SPngStreamState so libpng longjmp never skips them.
        void runStreamingPngRead(png_structp pngPtr, png_infop infoPtr, std::FILE* file, int targetSize, const std::atomic<bool>& cancelled, const std::atomic<bool>& shutdown,
                                 SPngStreamState& state) {
            contract_assert(targetSize > 0);
            if (setjmp(png_jmpbuf(pngPtr)) != 0) {
                state.ok = false;
                return;
            }

            png_init_io(pngPtr, file);
            png_read_info(pngPtr, infoPtr);

            state.srcWidth      = png_get_image_width(pngPtr, infoPtr);
            state.srcHeight     = png_get_image_height(pngPtr, infoPtr);
            const int colorType = png_get_color_type(pngPtr, infoPtr);
            const int bitDepth  = png_get_bit_depth(pngPtr, infoPtr);
            const int interlace = png_get_interlace_type(pngPtr, infoPtr);

            if (state.srcWidth == 0 || state.srcHeight == 0 || state.srcWidth > static_cast<std::uint32_t>(CThumbnailPngCodec::kMaxImageDimension) ||
                state.srcHeight > static_cast<std::uint32_t>(CThumbnailPngCodec::kMaxImageDimension) || interlace != PNG_INTERLACE_NONE)
                return;

            configureRgbaTransforms(pngPtr, infoPtr, colorType, bitDepth);

            const QSize scaledSize = QSize(static_cast<int>(state.srcWidth), static_cast<int>(state.srcHeight)).scaled(targetSize, targetSize, Qt::KeepAspectRatio);
            state.dstWidth         = std::max(1, scaledSize.width());
            state.dstHeight        = std::max(1, scaledSize.height());

            const std::size_t rowBytes = png_get_rowbytes(pngPtr, infoPtr);
            if (rowBytes < static_cast<std::size_t>(state.srcWidth) * 4U)
                return;

            state.rowBuffer.resize(rowBytes);
            const std::size_t dstPixels = static_cast<std::size_t>(state.dstWidth) * static_cast<std::size_t>(state.dstHeight);
            state.accumBuffer.assign(dstPixels * 4U, 0ULL);
            state.countBuffer.assign(dstPixels, 0U);

            const std::uint64_t srcW = state.srcWidth;
            const std::uint64_t srcH = state.srcHeight;
            const std::uint64_t dstW = static_cast<std::uint64_t>(state.dstWidth);
            const std::uint64_t dstH = static_cast<std::uint64_t>(state.dstHeight);

            state.xMap.resize(state.srcWidth);
            for (std::uint32_t sx = 0; sx < state.srcWidth; ++sx)
                state.xMap[sx] = static_cast<std::uint16_t>((static_cast<std::uint64_t>(sx) * dstW) / srcW);

            std::uint64_t* const       accumBase = state.accumBuffer.data();
            std::uint32_t* const       countBase = state.countBuffer.data();
            const std::uint16_t* const xMapData  = state.xMap.data();

            for (std::uint32_t sy = 0; sy < state.srcHeight; ++sy) {
                if ((sy & 63U) == 0U && (cancelled.load(std::memory_order_relaxed) || shutdown.load(std::memory_order_relaxed))) {
                    state.cancelled = true;
                    return;
                }
                png_read_row(pngPtr, state.rowBuffer.data(), nullptr);
                const std::size_t    dy       = static_cast<std::size_t>((static_cast<std::uint64_t>(sy) * dstH) / srcH);
                const std::size_t    dstRowOf = dy * static_cast<std::size_t>(dstW);
                std::uint64_t* const accRow   = accumBase + dstRowOf * 4U;
                std::uint32_t* const cntRow   = countBase + dstRowOf;
                const png_byte*      srcRow   = state.rowBuffer.data();
                for (std::uint32_t sx = 0; sx < state.srcWidth; ++sx) {
                    const std::size_t dx     = xMapData[sx];
                    const std::size_t accIdx = dx * 4U;
                    const std::size_t srcIdx = static_cast<std::size_t>(sx) * 4U;
                    accRow[accIdx + 0U] += srcRow[srcIdx + 0U];
                    accRow[accIdx + 1U] += srcRow[srcIdx + 1U];
                    accRow[accIdx + 2U] += srcRow[srcIdx + 2U];
                    accRow[accIdx + 3U] += srcRow[srcIdx + 3U];
                    ++cntRow[dx];
                }
            }
            state.ok = true;
        }

        struct SCachedPngReadState {
            QImage                 image;
            std::vector<png_bytep> rowPointers;
            bool                   foundMtime = false;
            bool                   mtimeMatch = false;
            bool                   ok         = false;
        };

        void readCachedPngBody(png_structp pngPtr, png_infop infoPtr, std::FILE* file, std::string_view expectedMtime, SCachedPngReadState& state) {
            if (setjmp(png_jmpbuf(pngPtr)) != 0) {
                state.ok = false;
                return;
            }

            // Skip zTXt chunks so bloated source metadata (e.g., drawio mxfile XML) is never decompressed.
            static constexpr png_byte kIgnoredChunks[] = {'z', 'T', 'X', 't', '\0'};
            png_set_keep_unknown_chunks(pngPtr, PNG_HANDLE_CHUNK_NEVER, kIgnoredChunks, 1);

            png_init_io(pngPtr, file);
            png_read_info(pngPtr, infoPtr);

            png_textp textChunks = nullptr;
            int       numText    = 0;
            if (png_get_text(pngPtr, infoPtr, &textChunks, &numText) > 0 && textChunks != nullptr) {
                for (int idx = 0; idx < numText; ++idx) {
                    if (textChunks[idx].key != nullptr && std::strcmp(textChunks[idx].key, "Thumb::MTime") == 0) {
                        state.foundMtime = true;
                        if (textChunks[idx].text != nullptr && std::string_view(textChunks[idx].text) == expectedMtime)
                            state.mtimeMatch = true;
                        break;
                    }
                }
            }
            if (!state.foundMtime || !state.mtimeMatch)
                return;

            const std::uint32_t width     = png_get_image_width(pngPtr, infoPtr);
            const std::uint32_t height    = png_get_image_height(pngPtr, infoPtr);
            const int           colorType = png_get_color_type(pngPtr, infoPtr);
            const int           bitDepth  = png_get_bit_depth(pngPtr, infoPtr);
            if (width == 0 || height == 0 || width > static_cast<std::uint32_t>(CThumbnailPngCodec::kMaxImageDimension) ||
                height > static_cast<std::uint32_t>(CThumbnailPngCodec::kMaxImageDimension))
                return;

            configureRgbaTransforms(pngPtr, infoPtr, colorType, bitDepth);

            state.image = QImage(static_cast<int>(width), static_cast<int>(height), QImage::Format_RGBA8888);
            if (state.image.isNull())
                return;
            state.rowPointers.resize(height);
            for (std::uint32_t y = 0; y < height; ++y)
                state.rowPointers[y] = reinterpret_cast<png_bytep>(state.image.scanLine(static_cast<int>(y)));

            png_read_image(pngPtr, state.rowPointers.data());
            png_read_end(pngPtr, nullptr);
            state.ok = true;
        }

    } // namespace

    QImage CThumbnailPngCodec::readPngScaled(const QString& filePath, int targetSize, const std::atomic<bool>& cancelled, const std::atomic<bool>& shutdown, bool& wasCancelled) {
        wasCancelled             = false;
        const QByteArray encoded = QFile::encodeName(filePath);
        CScopedFile      file(std::fopen(encoded.constData(), "rb"));
        if (!file)
            return {};

        CPngReadGuard guard;
        if (!guard.isValid())
            return {};

        SPngStreamState state;
        runStreamingPngRead(guard.png(), guard.info(), file.get(), targetSize, cancelled, shutdown, state);
        wasCancelled = state.cancelled;
        if (!state.ok || state.cancelled)
            return {};

        QImage output(state.dstWidth, state.dstHeight, QImage::Format_RGBA8888);
        for (int y = 0; y < state.dstHeight; ++y) {
            auto*             dstLine  = reinterpret_cast<std::uint8_t*>(output.scanLine(y));
            const std::size_t dstRowOf = static_cast<std::size_t>(y) * static_cast<std::size_t>(state.dstWidth);
            for (int x = 0; x < state.dstWidth; ++x) {
                const std::size_t   dstIdx = dstRowOf + static_cast<std::size_t>(x);
                const std::uint32_t count  = state.countBuffer[dstIdx];
                const std::size_t   accIdx = dstIdx * 4U;
                const std::size_t   outIdx = static_cast<std::size_t>(x) * 4U;
                if (count > 0U) {
                    dstLine[outIdx + 0U] = static_cast<std::uint8_t>(state.accumBuffer[accIdx + 0U] / count);
                    dstLine[outIdx + 1U] = static_cast<std::uint8_t>(state.accumBuffer[accIdx + 1U] / count);
                    dstLine[outIdx + 2U] = static_cast<std::uint8_t>(state.accumBuffer[accIdx + 2U] / count);
                    dstLine[outIdx + 3U] = static_cast<std::uint8_t>(state.accumBuffer[accIdx + 3U] / count);
                } else {
                    dstLine[outIdx + 0U] = 0U;
                    dstLine[outIdx + 1U] = 0U;
                    dstLine[outIdx + 2U] = 0U;
                    dstLine[outIdx + 3U] = 0U;
                }
            }
        }
        return output;
    }

    bool CThumbnailPngCodec::loadCachedThumbnail(const QString& cachePath, const QString& expectedMtime, QImage& outImage) {
        const QByteArray encoded = QFile::encodeName(cachePath);
        CScopedFile      file(std::fopen(encoded.constData(), "rb"));
        if (!file)
            return false;

        CPngReadGuard guard;
        if (guard.isValid()) {
            const QByteArray    expectedUtf8 = expectedMtime.toUtf8();
            SCachedPngReadState state;
            readCachedPngBody(guard.png(), guard.info(), file.get(), std::string_view(expectedUtf8.constData(), static_cast<std::size_t>(expectedUtf8.size())), state);
            if (state.ok) {
                outImage = std::move(state.image);
                return true;
            }
            if (state.foundMtime)
                return false;
        }
        file.reset();

        // Fallback only when Thumb::MTime was stored in a compressed text chunk by an external thumbnailer.
        QImageReader reader(cachePath);
        if (!reader.canRead())
            return false;
        QImage loaded = reader.read();
        if (loaded.isNull() || loaded.text(QStringLiteral("Thumb::MTime")) != expectedMtime)
            return false;
        outImage = std::move(loaded);
        return true;
    }

    QImage CThumbnailPngCodec::stripTextChunks(const QImage& source) {
        if (source.textKeys().isEmpty())
            return source;
        QImage img(source.size(), source.format());
        if (source.colorCount() > 0)
            img.setColorTable(source.colorTable());
        if (source.bytesPerLine() == img.bytesPerLine()) {
            std::memcpy(img.bits(), source.constBits(), static_cast<std::size_t>(source.sizeInBytes()));
        } else {
            const qsizetype rowBytes = std::min(source.bytesPerLine(), img.bytesPerLine());
            for (int y = 0; y < source.height(); ++y)
                std::memcpy(img.scanLine(y), source.constScanLine(y), static_cast<std::size_t>(rowBytes));
        }
        return img;
    }

} // namespace loaf
