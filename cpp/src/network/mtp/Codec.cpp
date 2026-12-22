#include "KmtpClient.hpp"

#include "../../core/Message.hpp"
#include "../../fs/file/Classifier.hpp"
#include "../../utils/StringUtil.hpp"

#include "qjsonarray.h"
#include "qjsondocument.h"
#include "qjsonobject.h"
#include "qstring.h"

#include <cmath>
#include <format>
#include <unordered_set>

namespace loaf {

    TResult<std::vector<SFileEntry>> CMtpService::decodeEntries(const SMtpLocation& location, std::string_view json) {
        QJsonParseError     err{};
        const QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromRawData(json.data(), static_cast<qsizetype>(json.size())), &err);
        if (err.error != QJsonParseError::NoError || !doc.isObject()) {
            return std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::MtpErrorParseResponse).text(err.errorString().toStdString()).toJsonString()));
        }
        const QJsonObject root = doc.object();
        if (const QJsonValue errVal = root.value(QStringLiteral("error")); errVal.isString() && !errVal.toString().isEmpty())
            return std::unexpected(SError::io(errVal.toString().toStdString()));

        const QJsonValue entriesVal = root.value(QStringLiteral("entries"));
        if (!entriesVal.isArray())
            return std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::MtpErrorMissingEntries).toJsonString()));

        std::vector<SFileEntry>         out;
        std::unordered_set<std::string> names;
        for (const QJsonValue& v : entriesVal.toArray()) {
            if (!v.isObject())
                continue;
            const QJsonObject item = v.toObject();
            const std::string name = item.value(QStringLiteral("name")).toString().toStdString();
            if (!isValidPathComponent(name) || !names.insert(name).second)
                return std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::MtpErrorInvalidFilename).toJsonString()));
            const auto childLoc = location.child(name);
            if (!childLoc)
                continue;
            const bool   isDir      = item.value(QStringLiteral("is_dir")).toBool(false);
            const auto   classified = CFileClassifier::classify(name, isDir);
            const double rawSize    = item.value(QStringLiteral("size")).toDouble(0.0);
            const double rawMod     = item.value(QStringLiteral("modified")).toDouble(0.0);
            out.push_back(SFileEntry{
                .name        = name,
                .nameLower   = toLowerCopy(name),
                .path        = childLoc->url(),
                .isDir       = isDir,
                .isSymlink   = false,
                .isHidden    = name.starts_with('.'),
                .size        = (std::isfinite(rawSize) && rawSize >= 0.0 && rawSize < 18446744073709551616.0) ? static_cast<std::uint64_t>(rawSize) : 0ULL,
                .modified    = (std::isfinite(rawMod) && rawMod >= -9223372036854775808.0 && rawMod < 9223372036854775808.0) ? static_cast<std::int64_t>(rawMod) : 0LL,
                .icon        = classified.icon,
                .systemIcon  = classified.systemIcon,
                .category    = classified.category,
                .thumbable   = false,
                .detail      = "MTP",
                .displayName = name,
            });
        }
        return out;
    }

    TResult<SMtpStatResponse> CMtpService::decodeStatResponse(std::string_view json) {
        QJsonParseError     err{};
        const QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromRawData(json.data(), static_cast<qsizetype>(json.size())), &err);
        if (err.error != QJsonParseError::NoError || !doc.isObject())
            return std::unexpected(SError::invalidArgument(err.errorString().toStdString()));

        const QJsonObject obj = doc.object();
        SMtpStatResponse  resp;
        if (obj.value(QStringLiteral("exists")).isBool())
            resp.exists = obj.value(QStringLiteral("exists")).toBool();
        if (obj.value(QStringLiteral("name")).isString())
            resp.name = obj.value(QStringLiteral("name")).toString().toStdString();
        if (obj.value(QStringLiteral("is_dir")).isBool())
            resp.isDir = obj.value(QStringLiteral("is_dir")).toBool();
        if (obj.value(QStringLiteral("size")).isDouble()) {
            const double d = obj.value(QStringLiteral("size")).toDouble();
            if (std::isfinite(d) && d >= 0.0 && d < 18446744073709551616.0)
                resp.size = static_cast<std::uint64_t>(d);
        }
        if (obj.value(QStringLiteral("modified")).isDouble()) {
            const double d = obj.value(QStringLiteral("modified")).toDouble();
            if (std::isfinite(d) && d >= -9223372036854775808.0 && d < 9223372036854775808.0)
                resp.modified = static_cast<std::int64_t>(d);
        }
        if (obj.value(QStringLiteral("error")).isString())
            resp.error = obj.value(QStringLiteral("error")).toString().toStdString();
        return resp;
    }

    std::pair<std::string_view, std::string_view> CMtpService::splitName(std::string_view name) {
        const std::size_t dot = name.rfind('.');
        if (dot != std::string_view::npos && dot > 0 && dot + 1 < name.size())
            return {name.substr(0, dot), name.substr(dot + 1)};
        return {name, {}};
    }

    std::string CMtpService::sanitizeFilename(std::string_view name) {
        const QString q = QString::fromUtf8(name.data(), static_cast<qsizetype>(name.size()));
        QString       out;
        out.reserve(q.size());
        for (const QChar c : q) {
            if (c.isLetterOrNumber() || c == QLatin1Char('.') || c == QLatin1Char('-') || c == QLatin1Char('_'))
                out.append(c);
            else
                out.append(QLatin1Char('_'));
        }
        const std::string res = out.toStdString();
        if (res.empty() || res == "." || res == "..")
            return "file";
        return res;
    }

    std::string CMtpService::findUniqueLocalName(const std::filesystem::path& dir, std::string_view originalName) {
        std::error_code ec;
        const auto      exists = [&](const std::string& candidate) {
            const auto st = std::filesystem::symlink_status(dir / candidate, ec);
            return !ec && st.type() != std::filesystem::file_type::not_found;
        };
        std::string base(originalName);
        if (!exists(base))
            return base;
        const auto [stem, ext] = splitName(originalName);
        for (std::uint64_t counter = 1;; ++counter) {
            const std::string candidate = ext.empty() ? std::format("{} ({})", stem, counter) : std::format("{} ({}).{}", stem, counter, ext);
            if (!exists(candidate))
                return candidate;
        }
    }

} // namespace loaf
