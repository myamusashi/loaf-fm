#include "MetadataCache.hpp"

#include "../../desktop/MetadataExtractor.hpp"

#include "qjsonarray.h"
#include "qjsondocument.h"

#include <algorithm>
#include <string_view>

namespace loaf {

    namespace {
        constexpr std::size_t kMaxMetadataEntries = 2000;
    } // namespace

    CPaneMetadataCache::CPaneMetadataCache() : mGeneration(std::make_shared<std::atomic<std::uint64_t>>(0)) {}

    void CPaneMetadataCache::cancel() {
        mGeneration->fetch_add(1, std::memory_order_seq_cst);
    }

    void CPaneMetadataCache::resetSilent() {
        mGeneration->fetch_add(1, std::memory_order_seq_cst);
        TMetaMap{}.swap(mEntryMeta);
    }

    bool CPaneMetadataCache::clearAndBump() {
        mGeneration->fetch_add(1, std::memory_order_seq_cst);
        if (mEntryMeta.empty())
            return false;
        TMetaMap{}.swap(mEntryMeta);
        ++mRevision;
        return true;
    }

    bool CPaneMetadataCache::setExtraColumns(const QString& columnsJson) {
        std::vector<std::string> next;
        const QJsonDocument      doc = QJsonDocument::fromJson(columnsJson.toUtf8());
        if (doc.isArray()) {
            for (const QJsonValue& v : doc.array()) {
                const std::string key = v.toString().toStdString();
                if (CMetadataExtractor::isExtraColumn(key))
                    next.push_back(key);
            }
        }
        if (next == mExtraColumns)
            return false;
        mExtraColumns = std::move(next);
        return true;
    }

    QString CPaneMetadataCache::value(const QString& path, const QString& key) const {
        if (mEntryMeta.empty())
            return {};
        const QByteArray pUtf8 = path.toUtf8();
        const auto       it    = mEntryMeta.find(std::string_view(pUtf8.constData(), static_cast<std::size_t>(pUtf8.size())));
        if (it == mEntryMeta.end())
            return {};
        const QByteArray kUtf8 = key.toUtf8();
        const auto       kit   = it->second.find(std::string_view(kUtf8.constData(), static_cast<std::size_t>(kUtf8.size())));
        if (kit == it->second.end())
            return {};
        return QString::fromStdString(kit->second);
    }

    void CPaneMetadataCache::startExtraction(const std::vector<EntryPtr>& visibleRows, const CGuiDispatcher& dispatcher, std::function<void()> onRevisionChanged) {
        const std::uint64_t metaGen = mGeneration->fetch_add(1, std::memory_order_seq_cst) + 1;
        if (mExtraColumns.empty() || visibleRows.empty()) {
            if (!mEntryMeta.empty()) {
                mEntryMeta.clear();
                ++mRevision;
                onRevisionChanged();
            }
            return;
        }

        const std::size_t        extractCount = std::min(visibleRows.size(), kMaxMetadataEntries);
        std::vector<std::string> paths;
        paths.reserve(extractCount);
        for (std::size_t idx = 0; idx < extractCount; ++idx)
            paths.push_back(visibleRows[idx]->path);

        const auto cols      = mExtraColumns;
        auto       genPtr    = mGeneration;
        const auto token     = dispatcher.token();
        auto       cancelled = [genPtr, metaGen]() { return genPtr->load(std::memory_order_seq_cst) != metaGen; };
        CMetadataExtractor::startExtractBatch(std::move(paths), cols, std::move(cancelled),
                                              [this, token, metaGen, genPtr, onRevisionChanged = std::move(onRevisionChanged)](CMetadataExtractor::TMetadataBatch batch) mutable {
                                                  if (genPtr->load(std::memory_order_seq_cst) != metaGen)
                                                      return;
                                                  CGuiDispatcher::post(
                                                      token, [this, metaGen, genPtr, batch = std::move(batch), onRevisionChanged = std::move(onRevisionChanged)]() mutable {
                                                          if (genPtr->load(std::memory_order_seq_cst) != metaGen)
                                                              return;
                                                          TMetaMap converted;
                                                          converted.reserve(batch.size());
                                                          for (auto& [filePath, colsMap] : batch) {
                                                              TMetaRowMap rowMap;
                                                              for (auto& [k, v] : colsMap)
                                                                  rowMap.emplace(std::move(k), std::move(v));
                                                              converted.emplace(std::move(filePath), std::move(rowMap));
                                                          }
                                                          mEntryMeta = std::move(converted);
                                                          ++mRevision;
                                                          onRevisionChanged();
                                                      });
                                              });
    }

} // namespace loaf
