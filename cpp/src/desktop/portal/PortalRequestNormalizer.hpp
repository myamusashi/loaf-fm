#pragma once

#include "../../core/Error.hpp"

#include "qjsonobject.h"

#include <string>
#include <string_view>

namespace loaf::portal {

    [[nodiscard]] bool                 isValidDbusRequestHandle(std::string_view handle);
    [[nodiscard]] TResult<QJsonObject> normalizeRequest(const QJsonObject& value);
    [[nodiscard]] TResult<QJsonObject> normalizeRequest(std::string_view rawJson);
    [[nodiscard]] std::string          normalizeRequestJson(std::string_view rawJson);

} // namespace loaf::portal
