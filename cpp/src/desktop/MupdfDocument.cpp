#include "MupdfDocument.hpp"

#include "qfile.h"

#include <stdckdint.h>
#include <mupdf/fitz.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>

namespace loaf {

    namespace {

        constexpr float                      kReflowPageWidthPt  = 595.0f;
        constexpr float                      kReflowPageHeightPt = 842.0f;
        constexpr float                      kReflowFontSizePt   = 12.0f;

        std::array<std::mutex, FZ_LOCK_MAX>& mupdfLocks() {
            // Intentionally immortal so MuPDF locks outlive thread_local CMupdfContext destructors on worker-thread exit.
            static auto* locks = new std::array<std::mutex, FZ_LOCK_MAX>();
            return *locks;
        }

        void lockMupdf(void*, int lockIndex) {
            mupdfLocks()[static_cast<std::size_t>(lockIndex)].lock();
        }

        void unlockMupdf(void*, int lockIndex) {
            mupdfLocks()[static_cast<std::size_t>(lockIndex)].unlock();
        }

        const fz_locks_context gMupdfLocksContext = {
            nullptr,
            &lockMupdf,
            &unlockMupdf,
        };

        class CMupdfContext {
          public:
            explicit CMupdfContext(std::size_t storeLimitBytes) : mContext(fz_new_context(nullptr, &gMupdfLocksContext, storeLimitBytes)) {
                if (mContext != nullptr) {
                    fz_set_error_callback(mContext, [](void*, const char*) {}, nullptr);
                    fz_set_warning_callback(mContext, [](void*, const char*) {}, nullptr);
                    fz_register_document_handlers(mContext);
                }
            }

            ~CMupdfContext() {
                if (mContext != nullptr)
                    fz_drop_context(mContext);
            }

            CMupdfContext(const CMupdfContext&)                       = delete;
            CMupdfContext&            operator=(const CMupdfContext&) = delete;

            [[nodiscard]] fz_context* get() const noexcept {
                return mContext;
            }

          private:
            fz_context* mContext = nullptr;
        };

        struct SMupdfCountState {
            fz_document* document = nullptr;
            int          pages    = 0;
        };

        struct SMupdfRenderState {
            fz_document* document = nullptr;
            fz_page*     page     = nullptr;
            fz_pixmap*   pixmap   = nullptr;
            fz_device*   device   = nullptr;
            QImage       image;
            bool         ok = false;
        };

        void layoutIfReflowable(fz_context* context, fz_document* document) {
            if (fz_is_document_reflowable(context, document) != 0)
                fz_layout_document(context, document, kReflowPageWidthPt, kReflowPageHeightPt, kReflowFontSizePt);
        }

        void countPagesInContext(fz_context* context, const char* filePath, SMupdfCountState& state) {
            fz_try(context) {
                state.document = fz_open_document(context, filePath);
                if (state.document != nullptr && fz_needs_password(context, state.document) == 0) {
                    layoutIfReflowable(context, state.document);
                    const int n = fz_count_pages(context, state.document);
                    state.pages = n > 0 ? n : 0;
                }
            }
            fz_always(context) {
                if (state.document != nullptr) {
                    fz_drop_document(context, state.document);
                    state.document = nullptr;
                }
                fz_empty_store(context);
            }
            fz_catch(context) {
                state.pages = 0;
            }
        }

        void renderPageInContext(fz_context* context, const char* filePath, int zeroBasedPage, int targetSize, bool fitMaxEdge, fz_cookie* cookie, SMupdfRenderState& state) {
            fz_try(context) {
                state.document = fz_open_document(context, filePath);
                if (state.document != nullptr && fz_needs_password(context, state.document) == 0) {
                    layoutIfReflowable(context, state.document);
                    const int pageCount = fz_count_pages(context, state.document);
                    if (zeroBasedPage >= 0 && zeroBasedPage < pageCount) {
                        state.page               = fz_load_page(context, state.document, zeroBasedPage);
                        const fz_rect bounds     = fz_bound_page(context, state.page);
                        const float   pageWidth  = bounds.x1 - bounds.x0;
                        const float   pageHeight = bounds.y1 - bounds.y0;
                        if (pageWidth > 0.0f && pageHeight > 0.0f && std::isfinite(pageWidth) && std::isfinite(pageHeight)) {
                            const float maxDim        = std::max(pageWidth, pageHeight);
                            float       scale         = fitMaxEdge ? (static_cast<float>(targetSize) / maxDim) : (static_cast<float>(targetSize) / pageWidth);
                            const float maxScale      = static_cast<float>(CMupdfDocument::kMaxRenderedEdge) / maxDim;
                            scale                     = std::min(scale, maxScale);
                            const fz_matrix transform = fz_scale(scale, scale);
                            const fz_irect  box       = fz_round_rect(fz_transform_rect(bounds, transform));
                            const int       outWidth  = box.x1 - box.x0;
                            const int       outHeight = box.y1 - box.y0;
                            if (outWidth > 0 && outHeight > 0 && outWidth <= CMupdfDocument::kMaxRenderedEdge && outHeight <= CMupdfDocument::kMaxRenderedEdge) {
                                state.pixmap = fz_new_pixmap_with_bbox(context, fz_device_rgb(context), box, nullptr, 0);
                                fz_clear_pixmap_with_value(context, state.pixmap, 255);
                                state.device = fz_new_draw_device(context, fz_identity, state.pixmap);
                                fz_run_page_contents(context, state.page, state.device, transform, cookie);
                                fz_close_device(context, state.device);
                                if (cookie->abort == 0 && state.pixmap != nullptr && state.pixmap->w > 0 && state.pixmap->h > 0 && state.pixmap->n == 3) {
                                    state.image = QImage(state.pixmap->w, state.pixmap->h, QImage::Format_RGB888);
                                    for (int y = 0; y < state.pixmap->h; ++y) {
                                        std::memcpy(state.image.scanLine(y), state.pixmap->samples + static_cast<std::size_t>(y) * static_cast<std::size_t>(state.pixmap->stride),
                                                    static_cast<std::size_t>(state.pixmap->w) * 3U);
                                    }
                                    state.ok = true;
                                }
                            }
                        }
                    }
                }
            }
            fz_always(context) {
                if (state.device != nullptr) {
                    fz_drop_device(context, state.device);
                    state.device = nullptr;
                }
                if (state.pixmap != nullptr) {
                    fz_drop_pixmap(context, state.pixmap);
                    state.pixmap = nullptr;
                }
                if (state.page != nullptr) {
                    fz_drop_page(context, state.page);
                    state.page = nullptr;
                }
                if (state.document != nullptr) {
                    fz_drop_document(context, state.document);
                    state.document = nullptr;
                }
                fz_empty_store(context);
            }
            fz_catch(context) {
                state.ok    = false;
                state.image = {};
            }
        }

    } // namespace

    int CMupdfDocument::countPages(const QString& filePath, std::size_t storeLimitBytes) {
        thread_local CMupdfContext threadContext(storeLimitBytes);
        fz_context*                context = threadContext.get();
        if (context == nullptr)
            return 0;
        const QByteArray encodedPath = QFile::encodeName(filePath);
        SMupdfCountState state;
        countPagesInContext(context, encodedPath.constData(), state);
        return state.pages;
    }

    SThumbnailRenderResult CMupdfDocument::renderPage(const QString& filePath, int zeroBasedPage, int targetSize, bool fitMaxEdge, const std::atomic<bool>& cancelled,
                                                      std::stop_token stopToken, std::size_t storeLimitBytes) {
        if (cancelled.load(std::memory_order_relaxed) || stopToken.stop_requested())
            return {EThumbnailRenderStatus::Cancelled, {}};
        if (targetSize <= 0 || zeroBasedPage < 0)
            return {EThumbnailRenderStatus::Failed, {}};

        thread_local CMupdfContext threadContext(storeLimitBytes);
        fz_context*                context = threadContext.get();
        if (context == nullptr)
            return {EThumbnailRenderStatus::TransientError, {}};

        const QByteArray   encodedPath = QFile::encodeName(filePath);
        fz_cookie          cookie{};
        std::stop_callback abortCallback(stopToken, [&cookie]() noexcept { std::atomic_ref<int>(cookie.abort).store(1, std::memory_order_relaxed); });
        SMupdfRenderState  state;
        renderPageInContext(context, encodedPath.constData(), zeroBasedPage, targetSize, fitMaxEdge, &cookie, state);

        if (cancelled.load(std::memory_order_relaxed) || stopToken.stop_requested() || cookie.abort != 0)
            return {EThumbnailRenderStatus::Cancelled, {}};
        if (!state.ok || state.image.isNull())
            return {EThumbnailRenderStatus::Failed, {}};
        return {EThumbnailRenderStatus::Ok, std::move(state.image)};
    }

} // namespace loaf
