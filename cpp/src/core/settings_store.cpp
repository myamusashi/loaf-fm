#include "settings_store.hpp"

#include "admin_snapshot.hpp"
#include "util.hpp"

#include "qbytearray.h"
#include "qjsonarray.h"
#include "qjsondocument.h"
#include "qjsonobject.h"
#include "qjsonvalue.h"
#include "qloggingcategory.h"

#include <ctime>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>

namespace loaf {

    namespace {

        Q_LOGGING_CATEGORY(lcSettings, "loaf.settings")

        using TSettingsMap = std::map<std::string, std::string, std::less<>>;

        std::mutex                  gSettingsMutex;
        std::mutex                  gSettingsDiskMutex;
        std::optional<TSettingsMap> gSettingsCache;

        std::filesystem::path       settingsFile() {
            return configHome() / "loaf" / "config.json";
        }

        std::optional<std::string> readFileText(const std::filesystem::path& path) {
            std::ifstream in(path, std::ios::binary | std::ios::ate);
            if (!in)
                return std::nullopt;
            const auto sz = in.tellg();
            if (sz < 0)
                return std::nullopt;
            std::string out(static_cast<std::size_t>(sz), '\0');
            in.seekg(0, std::ios::beg);
            if (!out.empty() && !in.read(out.data(), static_cast<std::streamsize>(out.size())))
                return std::nullopt;
            return out;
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

        TSettingsMap loadSettingsUnlocked() {
            TSettingsMap map;
            const auto   path = settingsFile();
            if (const auto content = readFileText(path); content.has_value()) {
                QJsonParseError     parseErr{};
                const QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromRawData(content->data(), static_cast<qsizetype>(content->size())), &parseErr);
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

    } // namespace

    std::optional<std::string> CSettingsStore::get(std::string_view key) {
        std::scoped_lock lock(gSettingsMutex);
        if (!gSettingsCache.has_value())
            gSettingsCache = loadSettingsUnlocked();
        const auto it = gSettingsCache->find(key);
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
        std::scoped_lock diskLock(gSettingsDiskMutex);
        TSettingsMap     snapshot;
        {
            std::scoped_lock lock(gSettingsMutex);
            if (!gSettingsCache.has_value())
                gSettingsCache = loadSettingsUnlocked();
            const auto it = gSettingsCache->find(key);
            if (it != gSettingsCache->end() && it->second == value)
                return;
            if (it != gSettingsCache->end())
                it->second.assign(value);
            else
                gSettingsCache->emplace(std::string(key), std::string(value));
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

} // namespace loaf
