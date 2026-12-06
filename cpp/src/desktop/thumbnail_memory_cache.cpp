#include "thumbnail_memory_cache.hpp"

#include <functional>
#include <string_view>

namespace loaf {

    std::size_t SThumbnailCacheKeyHash::operator()(const SThumbnailCacheKey& key) const noexcept {
        std::size_t hash = std::hash<std::string_view>{}(std::string_view(key.rawPath.constData(), static_cast<std::size_t>(key.rawPath.size())));
        hash ^= std::hash<qint64>{}(key.mtime) + 0x9e3779b9U + (hash << 6U) + (hash >> 2U);
        hash ^= std::hash<int>{}(key.width) + 0x9e3779b9U + (hash << 6U) + (hash >> 2U);
        hash ^= std::hash<int>{}(key.height) + 0x9e3779b9U + (hash << 6U) + (hash >> 2U);
        hash ^= static_cast<std::size_t>((key.cover ? 1 : 0) | (key.roundCorners ? 2 : 0)) << 1U;
        return hash;
    }

    CThumbnailMemoryCache::CThumbnailMemoryCache(std::size_t maxBytes) : mMaxBytes(maxBytes) {}

    CThumbnailMemoryCache& CThumbnailMemoryCache::shared() {
        static CThumbnailMemoryCache instance;
        return instance;
    }

    bool CThumbnailMemoryCache::lookup(const SThumbnailCacheKey& key, QImage& outImage) {
        QMutexLocker lock(&mMutex);
        const auto   it = mIndex.find(key);
        if (it == mIndex.end())
            return false;
        mLru.splice(mLru.begin(), mLru, it->second);
        outImage = it->second->image;
        return true;
    }

    void CThumbnailMemoryCache::insert(const SThumbnailCacheKey& key, const QImage& image) {
        if (image.isNull() || image.width() <= 1 || image.height() <= 1)
            return;
        const std::size_t bytes = static_cast<std::size_t>(image.sizeInBytes());
        if (bytes == 0U || bytes > mMaxBytes / 4U)
            return;
        QMutexLocker lock(&mMutex);
        if (const auto it = mIndex.find(key); it != mIndex.end()) {
            mTotalBytes -= it->second->bytes;
            it->second->image = image;
            it->second->bytes = bytes;
            mTotalBytes += bytes;
            mLru.splice(mLru.begin(), mLru, it->second);
        } else {
            mLru.push_front(SEntry{key, image, bytes});
            mIndex.emplace(mLru.front().key, mLru.begin());
            mTotalBytes += bytes;
        }
        while (mTotalBytes > mMaxBytes && !mLru.empty()) {
            mTotalBytes -= mLru.back().bytes;
            mIndex.erase(mLru.back().key);
            mLru.pop_back();
        }
    }

    void CThumbnailMemoryCache::clear() {
        QMutexLocker lock(&mMutex);
        mIndex.clear();
        mLru.clear();
        mTotalBytes = 0;
    }

    std::size_t CThumbnailMemoryCache::bytes() const {
        QMutexLocker lock(&mMutex);
        return mTotalBytes;
    }

} // namespace loaf
