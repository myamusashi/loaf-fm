#include "custom_icon_store.hpp"

#include "../core/async_process.hpp"
#include "../core/mount_uri_util.hpp"
#include "../core/settings_store.hpp"
#include "../core/util.hpp"

#include "qbytearray.h"
#include "qjsondocument.h"
#include "qjsonobject.h"
#include "qstring.h"
#include "qstringlist.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <format>
#include <functional>
#include <mutex>

namespace loaf {
    namespace {

        constexpr std::string_view                                  kCustomIconsKey = "customIcons";
        std::mutex                                                  gCustomIconsMutex;
        std::optional<std::unordered_map<std::string, std::string>> gCustomIconsCache;

        std::filesystem::path                                       customIconsDir() {
            return dataHome() / "loaf/custom-icons";
        }

        std::unordered_map<std::string, std::string> loadCustomIcons() {
            std::unordered_map<std::string, std::string> map;
            const auto                                   raw = CSettingsStore::get(kCustomIconsKey);
            if (!raw)
                return map;
            const QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromStdString(*raw));
            if (!doc.isObject())
                return map;
            const QJsonObject obj = doc.object();
            for (auto it = obj.constBegin(); it != obj.constEnd(); ++it) {
                if (it.value().isString())
                    map.emplace(it.key().toStdString(), it.value().toString().toStdString());
            }
            return map;
        }

        void saveCustomIcons(const std::unordered_map<std::string, std::string>& map) {
            QJsonObject obj;
            for (const auto& [k, v] : map)
                obj.insert(QString::fromStdString(k), QString::fromStdString(v));
            const QByteArray bytes = QJsonDocument(obj).toJson(QJsonDocument::Compact);
            CSettingsStore::set(kCustomIconsKey, bytes.toStdString());
        }

        std::optional<std::string> rawCustomIcon(std::string_view path) {
            std::scoped_lock lock(gCustomIconsMutex);
            if (!gCustomIconsCache)
                gCustomIconsCache = loadCustomIcons();
            const auto it = gCustomIconsCache->find(std::string(path));
            if (it == gCustomIconsCache->end())
                return std::nullopt;
            return it->second;
        }

        void gioRunStep(const QString& gioProgram, QStringList firstArgs, std::optional<QStringList> secondArgs = std::nullopt) {
            SAsyncProcessSpec spec;
            spec.program       = gioProgram;
            spec.args          = std::move(firstArgs);
            spec.timeoutMs     = 3000;
            spec.discardOutput = true;
            if (secondArgs.has_value()) {
                CAsyncProcess::start(std::move(spec), [gioProgram, nextArgs = std::move(*secondArgs)](const SAsyncProcessResult&) mutable {
                    SAsyncProcessSpec nextSpec;
                    nextSpec.program       = gioProgram;
                    nextSpec.args          = std::move(nextArgs);
                    nextSpec.timeoutMs     = 3000;
                    nextSpec.discardOutput = true;
                    CAsyncProcess::start(std::move(nextSpec), {});
                });
            } else {
                CAsyncProcess::start(std::move(spec), {});
            }
        }

        QStringList gioNameArgs(std::string_view path, std::optional<std::string_view> name) {
            QStringList args{QStringLiteral("set")};
            if (name) {
                args << QString::fromUtf8(path.data(), static_cast<qsizetype>(path.size())) << QStringLiteral("metadata::custom-icon-name")
                     << QString::fromUtf8(name->data(), static_cast<qsizetype>(name->size()));
            } else {
                args << QStringLiteral("-t") << QStringLiteral("unset") << QString::fromUtf8(path.data(), static_cast<qsizetype>(path.size()))
                     << QStringLiteral("metadata::custom-icon-name");
            }
            return args;
        }

        QStringList gioIconArgs(std::string_view path, const std::optional<std::filesystem::path>& icon) {
            QStringList args{QStringLiteral("set")};
            if (icon) {
                const std::string uri = "file://" + encodeFilePath(*icon);
                args << QString::fromUtf8(path.data(), static_cast<qsizetype>(path.size())) << QStringLiteral("metadata::custom-icon") << QString::fromStdString(uri);
            } else {
                args << QStringLiteral("-t") << QStringLiteral("unset") << QString::fromUtf8(path.data(), static_cast<qsizetype>(path.size()))
                     << QStringLiteral("metadata::custom-icon");
            }
            return args;
        }

        void gioSetName(std::string_view path, std::optional<std::string_view> name) {
            const auto gio = which("gio");
            if (!gio)
                return;
            gioRunStep(QString::fromStdString(gio->string()), gioNameArgs(path, name));
        }

        void gioSetIcon(std::string_view path, const std::optional<std::filesystem::path>& icon) {
            const auto gio = which("gio");
            if (!gio)
                return;
            gioRunStep(QString::fromStdString(gio->string()), gioIconArgs(path, icon));
        }

        void gioSetIconThenName(std::string_view path, const std::optional<std::filesystem::path>& icon, std::optional<std::string_view> name) {
            const auto gio = which("gio");
            if (!gio)
                return;
            gioRunStep(QString::fromStdString(gio->string()), gioIconArgs(path, icon), gioNameArgs(path, name));
        }

        void removeOwnedCustomIcon(const std::optional<std::string>& old) {
            if (!old.has_value() || !old->starts_with('/'))
                return;
            std::error_code ec;
            const auto      iconsRoot = std::filesystem::canonical(customIconsDir(), ec);
            if (ec)
                return;
            const std::filesystem::path candidate(*old);
            if (!candidate.has_parent_path() || !candidate.has_filename())
                return;
            ec.clear();
            const auto parent = std::filesystem::canonical(candidate.parent_path(), ec);
            if (ec)
                return;
            const auto resolved = parent / candidate.filename();
            auto       ir       = iconsRoot.begin();
            auto       ic       = resolved.begin();
            for (; ir != iconsRoot.end(); ++ir, ++ic) {
                if (ic == resolved.end() || *ic != *ir)
                    return;
            }
            if (ic == resolved.end())
                return;
            std::filesystem::remove(resolved, ec);
        }

    } // namespace

    std::unordered_map<std::string, std::string> CCustomIconStore::snapshot() {
        std::scoped_lock lock(gCustomIconsMutex);
        if (!gCustomIconsCache)
            gCustomIconsCache = loadCustomIcons();
        return *gCustomIconsCache;
    }

    std::optional<std::string> CCustomIconStore::get(std::string_view path) {
        const auto      val = rawCustomIcon(path);
        std::error_code ec;
        if (val && val->starts_with('/') && std::filesystem::is_regular_file(*val, ec) && !ec)
            return val;
        return std::nullopt;
    }

    std::optional<std::string> CCustomIconStore::spec(std::string_view path) {
        const auto val = rawCustomIcon(path);
        if (val && val->starts_with('{'))
            return val;
        return std::nullopt;
    }

    TResult<void> CCustomIconStore::setSpec(std::string_view path, std::string_view specJson) {
        std::error_code ec;
        if (!std::filesystem::exists(path, ec) || ec)
            return std::unexpected(SError::io(std::format("{} does not exist", path)));

        const QJsonDocument doc = QJsonDocument::fromJson(QByteArray(specJson.data(), static_cast<qsizetype>(specJson.size())));
        if (!doc.isObject())
            return std::unexpected(SError::invalidArgument("invalid icon"));
        const QJsonObject v    = doc.object();
        const QString     kind = v.value(QStringLiteral("kind")).toString();
        const QString     name = v.value(QStringLiteral("name")).toString();
        if ((kind != QLatin1StringView("glyph") && kind != QLatin1StringView("theme")) || name.isEmpty())
            return std::unexpected(SError::invalidArgument("invalid icon"));

        QJsonObject clean;
        clean.insert(QStringLiteral("kind"), kind);
        clean.insert(QStringLiteral("name"), name);
        clean.insert(QStringLiteral("color"), v.value(QStringLiteral("color")).toString());
        clean.insert(QStringLiteral("weight"), v.value(QStringLiteral("weight")).toString());
        const std::string          cleanStr = QJsonDocument(clean).toJson(QJsonDocument::Compact).toStdString();

        std::optional<std::string> old;
        {
            std::scoped_lock lock(gCustomIconsMutex);
            if (!gCustomIconsCache)
                gCustomIconsCache = loadCustomIcons();
            auto& map = *gCustomIconsCache;
            if (const auto it = map.find(std::string(path)); it != map.end())
                old = it->second;
            map[std::string(path)] = cleanStr;
            saveCustomIcons(map);
        }
        removeOwnedCustomIcon(old);
        if (kind == QLatin1StringView("theme"))
            gioSetIconThenName(path, std::nullopt, name.toStdString());
        else
            gioSetIcon(path, std::nullopt);
        return {};
    }

    TResult<std::filesystem::path> CCustomIconStore::storeCopy(const std::filesystem::path& dir, std::string_view path, const std::filesystem::path& imagePath) {
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        if (ec)
            return std::unexpected(SError::io(ec.message()));

        const std::size_t hash = std::hash<std::string_view>{}(path);
        std::string       ext  = imagePath.extension().string();
        if (!ext.empty() && ext.front() == '.')
            ext.erase(ext.begin());
        ext = ext.empty() ? "png" : toLowerCopy(ext);

        static std::atomic<std::uint64_t> gCounter{0};
        const auto nowNanos = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::system_clock::now().time_since_epoch()).count());
        const std::uint64_t uniqueStamp = nowNanos + gCounter.fetch_add(1, std::memory_order_relaxed);
        const auto          dest        = dir / std::format("{:016x}-{}.{}", hash, uniqueStamp, ext);
        std::filesystem::copy_file(imagePath, dest, std::filesystem::copy_options::overwrite_existing, ec);
        if (ec)
            return std::unexpected(SError::io(ec.message()));
        return dest;
    }

    TResult<void> CCustomIconStore::set(std::string_view path, const std::filesystem::path& imagePath) {
        std::error_code ec;
        if (!std::filesystem::exists(path, ec) || ec)
            return std::unexpected(SError::io(std::format("{} does not exist", path)));
        if (!std::filesystem::is_regular_file(imagePath, ec) || ec)
            return std::unexpected(SError::io(std::format("{} is not a file", imagePath.string())));

        const auto dest = storeCopy(customIconsDir(), path, imagePath);
        if (!dest)
            return std::unexpected(dest.error());

        std::optional<std::string> old;
        {
            std::scoped_lock lock(gCustomIconsMutex);
            if (!gCustomIconsCache)
                gCustomIconsCache = loadCustomIcons();
            auto& map = *gCustomIconsCache;
            if (const auto it = map.find(std::string(path)); it != map.end())
                old = it->second;
            map[std::string(path)] = dest->string();
            saveCustomIcons(map);
        }
        removeOwnedCustomIcon(old);
        gioSetIcon(path, *dest);
        return {};
    }

    void CCustomIconStore::moved(std::string_view fromPath, std::string_view toPath) {
        std::string icon;
        {
            std::scoped_lock lock(gCustomIconsMutex);
            if (!gCustomIconsCache)
                gCustomIconsCache = loadCustomIcons();
            auto&      map = *gCustomIconsCache;
            const auto it  = map.find(std::string(fromPath));
            if (it == map.end())
                return;
            icon = it->second;
            map.erase(it);
            map[std::string(toPath)] = icon;
            saveCustomIcons(map);
        }
        if (icon.starts_with('/')) {
            gioSetIcon(toPath, std::filesystem::path(icon));
        } else {
            const QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromStdString(icon));
            if (doc.isObject() && doc.object().value(QStringLiteral("kind")).toString() == QLatin1StringView("theme"))
                gioSetName(toPath, doc.object().value(QStringLiteral("name")).toString().toStdString());
        }
    }

    void CCustomIconStore::clear(std::string_view path) {
        std::optional<std::string> old;
        {
            std::scoped_lock lock(gCustomIconsMutex);
            if (!gCustomIconsCache)
                gCustomIconsCache = loadCustomIcons();
            auto&      map = *gCustomIconsCache;
            const auto it  = map.find(std::string(path));
            if (it != map.end()) {
                old = it->second;
                map.erase(it);
                saveCustomIcons(map);
            }
        }
        removeOwnedCustomIcon(old);
        gioSetIconThenName(path, std::nullopt, std::nullopt);
    }

} // namespace loaf
