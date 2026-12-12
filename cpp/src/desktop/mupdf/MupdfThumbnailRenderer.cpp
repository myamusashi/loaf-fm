#include "MupdfThumbnailRenderer.hpp"

#include "MupdfDocument.hpp"

namespace loaf {

    CMupdfThumbnailRenderer::CMupdfThumbnailRenderer(std::size_t storeLimitBytes) : mStoreLimitBytes(storeLimitBytes) {}

    bool CMupdfThumbnailRenderer::supportsMime(const QString& mimeType) const {
        return mimeType == QLatin1StringView("application/pdf");
    }

    SThumbnailRenderResult CMupdfThumbnailRenderer::render(const QString& filePath, int targetSize, std::chrono::milliseconds timeout, const std::atomic<bool>& cancelled,
                                                           std::stop_token stopToken) const {
        (void)timeout;
        return CMupdfDocument::renderPage(filePath, 0, targetSize, true, cancelled, std::move(stopToken), mStoreLimitBytes);
    }

} // namespace loaf
