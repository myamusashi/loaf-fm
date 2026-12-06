#include "portal_request_normalizer.hpp"

#include "../core/util.hpp"
#include "portal_filter.hpp"

#include "qjsonarray.h"
#include "qjsondocument.h"
#include "qstring.h"

#include <algorithm>
#include <format>
#include <optional>
#include <vector>

namespace loaf::portal {

    namespace {

        std::optional<std::string> jsonOptString(const QJsonObject& obj, const QString& key) {
            const QJsonValue v = obj.value(key);
            if (!v.isString())
                return std::nullopt;
            return v.toString().toStdString();
        }

        TResult<std::string> optionalPathField(const QJsonObject& obj, std::string_view key) {
            const auto val = jsonOptString(obj, QString::fromUtf8(key.data(), static_cast<qsizetype>(key.size())));
            if (!val)
                return std::string{};
            if (val->find('\0') != std::string::npos)
                return std::unexpected(SError::invalidArgument(std::format("{} contains a NUL byte", key)));
            if (!val->empty() && !val->starts_with('/'))
                return std::unexpected(SError::invalidArgument(std::format("{} is not an absolute path", key)));
            return *val;
        }

        TResult<std::string> plainStringField(const QJsonObject& obj, std::string_view key) {
            const auto val = jsonOptString(obj, QString::fromUtf8(key.data(), static_cast<qsizetype>(key.size())));
            if (!val)
                return std::string{};
            if (val->find('\0') != std::string::npos)
                return std::unexpected(SError::invalidArgument(std::format("{} contains a NUL byte", key)));
            return *val;
        }

        TResult<void> validateFileName(std::string_view name, std::string_view field) {
            if (name.empty())
                return {};
            if (name.find('/') != std::string_view::npos || name.find('\0') != std::string_view::npos)
                return std::unexpected(SError::invalidArgument(std::format("{} must be a plain file name", field)));
            if (name == "." || name == "..")
                return std::unexpected(SError::invalidArgument(std::format("{} must not be '.' or '..'", field)));
            return {};
        }

        std::optional<QJsonObject> normalizeFilterEntry(const QJsonValue& entry) {
            const auto parsed = SFilter::fromJson(entry);
            if (!parsed || !entry.isObject())
                return std::nullopt;
            QJsonObject              obj         = entry.toObject();
            std::vector<std::string> exts        = parsed->extensions();
            const QJsonValue         mimeExtsVal = obj.take(QStringLiteral("mime_extensions"));
            if (mimeExtsVal.isArray()) {
                for (const QJsonValue& m : mimeExtsVal.toArray()) {
                    if (!m.isString())
                        continue;
                    const std::string ext = toLowerCopy(m.toString().toStdString());
                    if (ext.starts_with('.') && ext.size() > 1 && ext.find('/') == std::string::npos && ext.find('\0') == std::string::npos &&
                        std::ranges::find(exts, ext) == exts.end()) {
                        exts.push_back(ext);
                    }
                }
            }
            QJsonArray extArr;
            for (const std::string& e : exts)
                extArr.append(QString::fromStdString(e));
            obj.insert(QStringLiteral("extensions"), extArr);
            return obj;
        }

        QJsonArray normalizeFilterList(const QJsonObject& root) {
            QJsonArray       out;
            const QJsonValue val = root.value(QStringLiteral("filters"));
            if (!val.isArray())
                return out;
            for (const QJsonValue& entry : val.toArray()) {
                if (auto obj = normalizeFilterEntry(entry))
                    out.append(*obj);
            }
            return out;
        }

        QJsonValue normalizeCurrentFilter(const QJsonObject& root) {
            if (auto obj = normalizeFilterEntry(root.value(QStringLiteral("current_filter"))))
                return *obj;
            return QJsonValue::Null;
        }

        QJsonArray normalizeChoiceList(const QJsonObject& root) {
            QJsonArray       out;
            const QJsonValue val = root.value(QStringLiteral("choices"));
            if (!val.isArray())
                return out;
            for (const QJsonValue& entry : val.toArray()) {
                if (!entry.isObject())
                    continue;
                const QJsonObject obj = entry.toObject();
                if (!obj.value(QStringLiteral("label")).isString() || !obj.value(QStringLiteral("id")).isString() || !obj.value(QStringLiteral("selected")).isString() ||
                    !obj.value(QStringLiteral("values")).isArray())
                    continue;
                bool valuesOk = true;
                for (const QJsonValue& v : obj.value(QStringLiteral("values")).toArray()) {
                    if (!v.isObject() || !v.toObject().value(QStringLiteral("id")).isString() || !v.toObject().value(QStringLiteral("label")).isString()) {
                        valuesOk = false;
                        break;
                    }
                }
                if (valuesOk)
                    out.append(obj);
            }
            return out;
        }

    } // namespace

    bool isValidDbusRequestHandle(std::string_view handle) {
        constexpr std::string_view kPrefix = "/org/freedesktop/portal/desktop/request/";
        if (!handle.starts_with(kPrefix) || handle.size() <= kPrefix.size() || handle.back() == '/')
            return false;
        const std::string_view tail      = handle.substr(kPrefix.size());
        int                    segments  = 1;
        bool                   prevSlash = true;
        for (const char ch : tail) {
            if (ch == '/') {
                if (prevSlash)
                    return false;
                prevSlash = true;
                ++segments;
                continue;
            }
            prevSlash         = false;
            const bool okChar = (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '_';
            if (!okChar)
                return false;
        }
        return segments >= 2;
    }

    TResult<QJsonObject> normalizeRequest(std::string_view rawJson) {
        QJsonParseError     err{};
        const QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromRawData(rawJson.data(), static_cast<qsizetype>(rawJson.size())), &err);
        if (err.error != QJsonParseError::NoError || !doc.isObject())
            return std::unexpected(SError::invalidArgument("malformed request: " + err.errorString().toStdString()));
        return normalizeRequest(doc.object());
    }

    TResult<QJsonObject> normalizeRequest(const QJsonObject& value) {
        const auto kindOpt = jsonOptString(value, QStringLiteral("kind"));
        if (!kindOpt)
            return std::unexpected(SError::invalidArgument("request kind is missing"));
        const std::string& kind = *kindOpt;
        if (kind != "open" && kind != "save" && kind != "save-files")
            return std::unexpected(SError::invalidArgument(std::format("unknown request kind '{}'", kind)));

        const auto handle = plainStringField(value, "handle");
        if (!handle)
            return std::unexpected(handle.error());
        if (!handle->starts_with('/'))
            return std::unexpected(SError::invalidArgument("request handle is not an object path"));

        std::string currentFile;
        if (kind == "save") {
            const auto cf = optionalPathField(value, "current_file");
            if (!cf)
                return std::unexpected(cf.error());
            currentFile = *cf;
        }
        const auto currentFolderRes = optionalPathField(value, "current_folder");
        if (!currentFolderRes)
            return std::unexpected(currentFolderRes.error());
        const std::string& currentFolder = *currentFolderRes;

        std::string        startFolder;
        if (!currentFolder.empty()) {
            startFolder = currentFolder;
        } else if (const std::size_t slash = currentFile.rfind('/'); slash != std::string::npos) {
            startFolder = currentFile.substr(0, slash);
        }

        std::string currentName;
        if (kind == "save") {
            currentName = jsonOptString(value, QStringLiteral("current_name")).value_or("");
            if (currentName.empty() && !currentFile.empty()) {
                const std::size_t slash = currentFile.rfind('/');
                currentName             = slash == std::string::npos ? currentFile : currentFile.substr(slash + 1);
            }
        }
        if (auto res = validateFileName(currentName, "current_name"); !res)
            return std::unexpected(res.error());

        QJsonArray filesArr;
        if (kind == "save-files") {
            const QJsonValue listVal = value.value(QStringLiteral("files"));
            if (!listVal.isArray())
                return std::unexpected(SError::invalidArgument("save-files requests need a 'files' list"));
            for (const QJsonValue& entry : listVal.toArray()) {
                if (!entry.isString())
                    return std::unexpected(SError::invalidArgument("files entries must be file names"));
                const std::string name = entry.toString().toStdString();
                if (auto res = validateFileName(name, "files"); !res)
                    return std::unexpected(res.error());
                filesArr.append(QString::fromStdString(name));
            }
        }

        QJsonArray       filters       = normalizeFilterList(value);
        const QJsonValue currentFilter = normalizeCurrentFilter(value);
        if (const auto parsedCurrent = SFilter::fromJson(currentFilter); parsedCurrent.has_value()) {
            bool matched = false;
            for (const QJsonValue& f : filters) {
                const auto parsedEntry = SFilter::fromJson(f);
                if (!parsedEntry.has_value())
                    continue;
                if (*parsedEntry == *parsedCurrent || (!parsedCurrent->name.empty() && parsedEntry->name == parsedCurrent->name)) {
                    matched = true;
                    break;
                }
            }
            if (!matched)
                filters.append(currentFilter);
        }

        bool appHasCatchAll = false;
        for (const QJsonValue& f : filters) {
            if (const auto parsed = SFilter::fromJson(f); parsed && parsed->isCatchAll()) {
                appHasCatchAll = true;
                break;
            }
        }

        QJsonObject spec;
        spec.insert(QStringLiteral("kind"), QString::fromStdString(kind));
        spec.insert(QStringLiteral("handle"), QString::fromStdString(*handle));
        spec.insert(QStringLiteral("app_id"), QString::fromStdString(jsonOptString(value, QStringLiteral("app_id")).value_or("")));
        spec.insert(QStringLiteral("parent_window"), QString::fromStdString(jsonOptString(value, QStringLiteral("parent_window")).value_or("")));
        spec.insert(QStringLiteral("title"), QString::fromStdString(jsonOptString(value, QStringLiteral("title")).value_or("")));
        spec.insert(QStringLiteral("accept_label"), QString::fromStdString(jsonOptString(value, QStringLiteral("accept_label")).value_or("")));
        spec.insert(QStringLiteral("modal"), value.value(QStringLiteral("modal")).toBool(true));
        spec.insert(QStringLiteral("multiple"), kind == "open" && value.value(QStringLiteral("multiple")).toBool(false));
        spec.insert(QStringLiteral("directory"), kind == "open" && value.value(QStringLiteral("directory")).toBool(false));
        spec.insert(QStringLiteral("start_folder"), QString::fromStdString(startFolder));
        spec.insert(QStringLiteral("current_name"), QString::fromStdString(currentName));
        spec.insert(QStringLiteral("current_file"), QString::fromStdString(currentFile));
        spec.insert(QStringLiteral("files"), filesArr);
        spec.insert(QStringLiteral("filters"), filters);
        spec.insert(QStringLiteral("app_has_catch_all"), appHasCatchAll);
        spec.insert(QStringLiteral("current_filter"), currentFilter);
        spec.insert(QStringLiteral("choices"), normalizeChoiceList(value));
        return spec;
    }

    std::string normalizeRequestJson(std::string_view rawJson) {
        const auto  normalized = normalizeRequest(rawJson);
        QJsonObject envelope;
        if (normalized) {
            envelope.insert(QStringLiteral("ok"), true);
            envelope.insert(QStringLiteral("spec"), *normalized);
        } else {
            envelope.insert(QStringLiteral("ok"), false);
            envelope.insert(QStringLiteral("error"), QString::fromStdString(normalized.error().message));
        }
        return QJsonDocument(envelope).toJson(QJsonDocument::Compact).toStdString();
    }

} // namespace loaf::portal
