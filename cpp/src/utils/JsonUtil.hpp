#pragma once

#include "qjsonarray.h"
#include "qjsondocument.h"
#include "qjsonvalue.h"
#include "qstring.h"

#include <cstdint>
#include <limits>
#include <string_view>

namespace loaf {

    [[nodiscard]] inline QJsonArray parseJsonArray(const QString& json) {
        const QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8());
        return doc.isArray() ? doc.array() : QJsonArray{};
    }

    [[nodiscard]] inline QJsonArray parseJsonArray(std::string_view json) {
        const QJsonDocument doc = QJsonDocument::fromJson(QByteArray(json.data(), static_cast<qsizetype>(json.size())));
        return doc.isArray() ? doc.array() : QJsonArray{};
    }

    [[nodiscard]] inline std::uint64_t jsonToUint64(const QJsonValue& value, std::uint64_t fallback = 0) noexcept {
        if (value.isDouble()) {
            const double d = value.toDouble();
            if (d >= 0.0 && d <= static_cast<double>(std::numeric_limits<std::uint64_t>::max()))
                return static_cast<std::uint64_t>(d);
        }
        return fallback;
    }

    [[nodiscard]] inline std::int64_t jsonToInt64(const QJsonValue& value, std::int64_t fallback = 0) noexcept {
        if (value.isDouble())
            return static_cast<std::int64_t>(value.toInteger(fallback));
        return fallback;
    }

} // namespace loaf
