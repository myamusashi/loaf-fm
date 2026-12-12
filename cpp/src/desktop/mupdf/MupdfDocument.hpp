#pragma once

#include "../thumbnail/ThumbnailRenderer.hpp"

#include "qstring.h"

#include <atomic>
#include <cstddef>
#include <stop_token>

namespace loaf {

    class CMupdfDocument {
      public:
        static constexpr std::size_t                kDefaultStoreLimitBytes = 32U * 1024U * 1024U;
        static constexpr int                        kMaxRenderedEdge        = 2400;

        [[nodiscard]] static int                    countPages(const QString& filePath, std::size_t storeLimitBytes = kDefaultStoreLimitBytes);

        [[nodiscard]] static SThumbnailRenderResult renderPage(const QString& filePath, int zeroBasedPage, int targetSize, bool fitMaxEdge, const std::atomic<bool>& cancelled,
                                                               std::stop_token stopToken = {}, std::size_t storeLimitBytes = kDefaultStoreLimitBytes);
    };

} // namespace loaf
