#pragma once

#include "qimage.h"
#include "qstring.h"

#include <atomic>

namespace loaf {

    class CThumbnailPngCodec {
      public:
        static constexpr int kMaxImageDimension = 16384;

        // Streams large non-interlaced PNGs row-by-row directly into a targetSize box-filtered QImage,
        // avoiding multi-tens-of-megabyte full-resolution RGBA allocations in QPngHandler.
        [[nodiscard]] static QImage readPngScaled(const QString& filePath, int targetSize, const std::atomic<bool>& cancelled, const std::atomic<bool>& shutdown,
                                                  bool& wasCancelled);

        [[nodiscard]] static bool   loadCachedThumbnail(const QString& cachePath, const QString& expectedMtime, QImage& outImage);

        // Strips foreign source PNG text chunks (e.g., drawio mxfile XML) before caching.
        [[nodiscard]] static QImage stripTextChunks(const QImage& source);
    };

} // namespace loaf
