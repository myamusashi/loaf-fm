#pragma once

#include "../ExternalThumbnailerRunner.hpp"

#include "qbytearray.h"
#include "qfileinfo.h"
#include "qimage.h"
#include "qsize.h"
#include "qstring.h"

#include <atomic>
#include <optional>

namespace loaf {

    struct SAsyncProcessResult;

    class CThumbnailWork {
      public:
        CThumbnailWork(const QByteArray& rawPath, qint64 mtimeHint, const QSize& requested, bool cover, bool roundCorners, const std::atomic<bool>& cancelled,
                       const std::atomic<bool>& shutdown);

        [[nodiscard]] bool                                  stopped() const;
        [[nodiscard]] QImage                                takeImage();
        [[nodiscard]] QString                               takeError();
        [[nodiscard]] bool                                  didUncachedDecode() const noexcept;
        [[nodiscard]] const QString&                        deferredCacheKey() const noexcept;
        [[nodiscard]] std::optional<SExternalThumbnailTask> takeExternalTask();

        void                                                produce();
        void                                                completeExternal(const SExternalThumbnailTask& task, const SAsyncProcessResult& procResult);

      private:
        enum class EGenResult {
            Ok,
            Failed,
            Transient,
            ExternalTool,
        };

        void                                  setEmptyFallback();
        EGenResult                            generate(const QFileInfo& info, int size, const QByteArray& uri, QImage& img);
        void                                  loadPlain(const QFileInfo& info);
        void                                  finish(const QImage& img);
        [[nodiscard]] QImage                  rounded(const QImage& img) const;
        [[nodiscard]] static QImage           roundedCropped(const QImage& img, int cropX, int cropY, int width, int height);

        QByteArray                            mRawPath;
        qint64                                mMtimeHint = 0;
        QString                               mPath;
        QSize                                 mRequested;
        bool                                  mCover        = false;
        bool                                  mRoundCorners = false;
        const std::atomic<bool>&              mCancelled;
        const std::atomic<bool>&              mShutdown;

        QImage                                mImage;
        QString                               mError;
        bool                                  mDidUncachedDecode = false;
        std::optional<SExternalThumbnailTask> mExternalTask;
        QString                               mDeferredCacheKey;
    };

} // namespace loaf
