#include "visit_tracker.hpp"

#include "util.hpp"

#include "qjsondocument.h"
#include "qjsonobject.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <optional>
#include <sstream>
#include <utility>

namespace loaf {
    namespace {

        std::mutex                                          gVisitsMutex;
        std::mutex                                          gVisitsDiskMutex;
        std::optional<std::map<std::string, std::uint32_t>> gVisitsCache;

        std::filesystem::path                               visitsFile() {
            return configHome() / "loaf" / "visits.json";
        }

        std::optional<std::string> readFileText(const std::filesystem::path& path) {
            std::ifstream in(path, std::ios::binary);
            if (!in)
                return std::nullopt;
            std::ostringstream ss;
            ss << in.rdbuf();
            return ss.str();
        }

        std::map<std::string, std::uint32_t> loadVisitsUnlocked() {
            std::map<std::string, std::uint32_t> map;
            if (const auto content = readFileText(visitsFile()); content.has_value()) {
                const QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromStdString(*content));
                if (doc.isObject()) {
                    const QJsonObject obj = doc.object();
                    for (auto it = obj.constBegin(); it != obj.constEnd(); ++it) {
                        if (it.value().isDouble() && it.value().toDouble() >= 0.0)
                            map.insert_or_assign(it.key().toStdString(), static_cast<std::uint32_t>(it.value().toInteger()));
                    }
                }
            }
            return map;
        }

    } // namespace

    void CVisitTracker::recordVisit(std::string_view path) {
        const std::string home = homeDir().string();
        if (path == home || path == "/" || !path.starts_with('/'))
            return;

        std::scoped_lock                     diskLock(gVisitsDiskMutex);
        std::map<std::string, std::uint32_t> snapshot;
        {
            std::scoped_lock lock(gVisitsMutex);
            if (!gVisitsCache.has_value())
                gVisitsCache = loadVisitsUnlocked();
            (*gVisitsCache)[std::string(path)] += 1;
            if (gVisitsCache->size() > 200) {
                std::vector<std::pair<std::string, std::uint32_t>> entries(gVisitsCache->begin(), gVisitsCache->end());
                std::ranges::sort(entries, [](const auto& a, const auto& b) { return a.second > b.second; });
                entries.resize(150);
                gVisitsCache->clear();
                for (auto& [k, c] : entries)
                    gVisitsCache->emplace(std::move(k), c);
            }
            snapshot = *gVisitsCache;
        }

        QJsonObject obj;
        for (const auto& [k, c] : snapshot)
            obj.insert(QString::fromStdString(k), static_cast<qint64>(c));
        const QByteArray bytes = QJsonDocument(obj).toJson(QJsonDocument::Compact);
        (void)writeAtomic(visitsFile(), std::string_view(bytes.constData(), static_cast<std::size_t>(bytes.size())));
    }

    std::vector<std::string> CVisitTracker::frequent(std::size_t limit) {
        std::vector<std::pair<std::string, std::uint32_t>> entries;
        {
            std::scoped_lock lock(gVisitsMutex);
            if (!gVisitsCache.has_value())
                gVisitsCache = loadVisitsUnlocked();
            entries.assign(gVisitsCache->begin(), gVisitsCache->end());
        }

        std::ranges::sort(entries, [](const auto& a, const auto& b) {
            if (a.second != b.second)
                return a.second > b.second;
            return a.first < b.first;
        });

        std::vector<std::string> result;
        result.reserve(std::min(limit, entries.size()));
        for (const auto& [path, count] : entries) {
            (void)count;
            std::error_code ec;
            if (std::filesystem::is_directory(path, ec)) {
                result.push_back(path);
                if (result.size() >= limit)
                    break;
            }
        }
        return result;
    }

} // namespace loaf
