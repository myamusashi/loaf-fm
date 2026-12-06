#pragma once

#include "qbytearray.h"
#include "qimage.h"
#include "qmutex.h"
#include "qtypes.h"

#include <cstddef>
#include <list>
#include <unordered_map>

namespace loaf {

    struct SThumbnailCacheKey {
        QByteArray rawPath;
        qint64     mtime        = 0;
        int        width        = 0;
        int        height       = 0;
        bool       cover        = false;
        bool       roundCorners = false;

        bool       operator==(const SThumbnailCacheKey&) const = default;
    };

    struct SThumbnailCacheKeyHash {
        std::size_t operator()(const SThumbnailCacheKey& key) const noexcept;
    };

    class CThumbnailMemoryCache {
      public:
        static constexpr std::size_t kDefaultMaxBytes = 16ULL * 1024ULL * 1024ULL;

        explicit CThumbnailMemoryCache(std::size_t maxBytes = kDefaultMaxBytes);

        static CThumbnailMemoryCache& shared();

        bool                          lookup(const SThumbnailCacheKey& key, QImage& outImage);
        void                          insert(const SThumbnailCacheKey& key, const QImage& image);
        void                          clear();
        [[nodiscard]] std::size_t     bytes() const;

      private:
        struct SEntry {
            SThumbnailCacheKey key;
            QImage             image;
            std::size_t        bytes = 0;
        };

        using TLruList = std::list<SEntry>;

        std::size_t                                                                        mMaxBytes = kDefaultMaxBytes;
        mutable QMutex                                                                     mMutex;
        TLruList                                                                           mLru;
        std::unordered_map<SThumbnailCacheKey, TLruList::iterator, SThumbnailCacheKeyHash> mIndex;
        std::size_t                                                                        mTotalBytes = 0;
    };

} // namespace loaf
