#include "settings_store.hpp"

#include "admin_snapshot.hpp"
#include "util.hpp"

#include "qjsonarray.h"
#include "qjsondocument.h"
#include "qjsonobject.h"
#include "qjsonvalue.h"
#include "qloggingcategory.h"

#include <algorithm>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <mutex>
#include <sstream>

namespace loaf {

    namespace {

        Q_LOGGING_CATEGORY(lcSettings, "loaf.settings")

        std::mutex                                          gSettingsMutex;
        std::mutex                                          gSettingsDiskMutex;
        std::optional<std::map<std::string, std::string>>   gSettingsCache;

        std::mutex                                          gVisitsMutex;
        std::mutex                                          gVisitsDiskMutex;
        std::optional<std::map<std::string, std::uint32_t>> gVisitsCache;

        std::filesystem::path                               configDir() {
            return configHome() / "loaf";
        }

        std::filesystem::path settingsFile() {
            return configDir() / "config.json";
        }

        std::filesystem::path visitsFile() {
            return configDir() / "visits.json";
        }

        std::optional<std::string> readFileText(const std::filesystem::path& path) {
            std::ifstream in(path, std::ios::binary);
            if (!in)
                return std::nullopt;
            std::ostringstream ss;
            ss << in.rdbuf();
            return ss.str();
        }

        std::string jsonValueToString(const QJsonValue& value) {
            if (value.isString())
                return value.toString().toStdString();
            if (value.isBool())
                return value.toBool() ? "true" : "false";
            if (value.isDouble())
                return QString::number(value.toDouble()).toStdString();
            if (value.isObject())
                return QJsonDocument(value.toObject()).toJson(QJsonDocument::Compact).toStdString();
            if (value.isArray())
                return QJsonDocument(value.toArray()).toJson(QJsonDocument::Compact).toStdString();
            return "null";
        }

        std::map<std::string, std::string> loadSettingsUnlocked() {
            std::map<std::string, std::string> map;
            const auto                         path = settingsFile();
            if (const auto content = readFileText(path); content.has_value()) {
                QJsonParseError     parseErr{};
                const QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromStdString(*content), &parseErr);
                if (parseErr.error == QJsonParseError::NoError && doc.isObject()) {
                    const QJsonObject obj = doc.object();
                    for (auto it = obj.constBegin(); it != obj.constEnd(); ++it)
                        map.insert_or_assign(it.key().toStdString(), jsonValueToString(it.value()));
                } else if (!content->empty()) {
                    std::error_code ec;
                    const auto      backup = path.parent_path() / std::format("config.json.corrupt.{}", static_cast<long long>(std::time(nullptr)));
                    std::filesystem::copy_file(path, backup, std::filesystem::copy_options::overwrite_existing, ec);
                    qCWarning(lcSettings) << "Corrupted config.json backed up to" << QString::fromStdString(backup.string());
                }
            }
            if (const auto& snapshot = CAdminSnapshot::imported(); snapshot.has_value()) {
                for (const auto& [k, v] : snapshot->settings)
                    map.insert_or_assign(k, v);
            }
            return map;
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

    std::optional<std::string> CSettingsStore::get(std::string_view key) {
        std::scoped_lock lock(gSettingsMutex);
        if (!gSettingsCache.has_value())
            gSettingsCache = loadSettingsUnlocked();
        const auto it = gSettingsCache->find(std::string(key));
        if (it == gSettingsCache->end())
            return std::nullopt;
        return it->second;
    }

    std::string CSettingsStore::getOr(std::string_view key, std::string_view defaultValue) {
        if (auto val = get(key); val.has_value() && !val->empty())
            return *val;
        return std::string(defaultValue);
    }

    bool CSettingsStore::getBool(std::string_view key, bool defaultValue) {
        const auto val = get(key);
        if (!val.has_value())
            return defaultValue;
        if (*val == "true" || *val == "1")
            return true;
        if (*val == "false" || *val == "0")
            return false;
        return defaultValue;
    }

    void CSettingsStore::set(std::string_view key, std::string_view value) {
        std::scoped_lock                   diskLock(gSettingsDiskMutex);
        std::map<std::string, std::string> snapshot;
        {
            std::scoped_lock lock(gSettingsMutex);
            if (!gSettingsCache.has_value())
                gSettingsCache = loadSettingsUnlocked();
            const std::string keyStr(key);
            const auto        it = gSettingsCache->find(keyStr);
            if (it != gSettingsCache->end() && it->second == value)
                return;
            gSettingsCache->insert_or_assign(keyStr, std::string(value));
            snapshot = *gSettingsCache;
        }

        QJsonObject obj;
        for (const auto& [k, v] : snapshot)
            obj.insert(QString::fromStdString(k), QString::fromStdString(v));

        const QByteArray bytes = QJsonDocument(obj).toJson(QJsonDocument::Indented);
        if (const auto res = writeAtomic(settingsFile(), std::string_view(bytes.constData(), static_cast<std::size_t>(bytes.size()))); !res.has_value())
            qCWarning(lcSettings) << "Could not save settings:" << res.error().toQString();
    }

    void CSettingsStore::setBool(std::string_view key, bool value) {
        set(key, value ? "true" : "false");
    }

    void CSettingsStore::recordVisit(std::string_view path) {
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

    std::vector<std::string> CSettingsStore::frequent(std::size_t limit) {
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
