#pragma once

#include "../../core/Error.hpp"
#include "../../core/Message.hpp"
#include "Client.hpp"

#include "qdbusmessage.h"
#include "qstring.h"
#include "qvariant.h"

#include <functional>
#include <string>
#include <string_view>

namespace loaf::udisks {

    inline constexpr int                   kListTimeoutMs        = 5000;
    inline constexpr int                   kActionTimeoutMs      = 25000;
    inline constexpr int                   kOpenDeviceTimeoutMs  = 120000;
    inline constexpr int                   kQuickFormatTimeoutMs = 180000;
    inline constexpr int                   kZeroEraseTimeoutMs   = 3600000;

    [[nodiscard]] QString                  serviceName();
    [[nodiscard]] QString                  rootPath();
    [[nodiscard]] bool                     isValidBlockDevice(std::string_view device);
    [[nodiscard]] std::string              resolveBlockObjectPath(std::string_view deviceOrObj);
    [[nodiscard]] std::string              unescapeObjectDevice(std::string_view objPath);
    [[nodiscard]] SError                   mapDbusError(const QDBusMessage& reply, EMessageKey fallbackKey);
    [[nodiscard]] TResult<SUdisksSnapshot> parseManagedObjectsReply(const QDBusMessage& reply);
    [[nodiscard]] QDBusMessage             makeMethod(const std::string& objPath, const QString& iface, const QString& method);
    [[nodiscard]] QDBusMessage             makePropGet(const std::string& objPath, const QString& iface, const QString& prop);
    [[nodiscard]] QVariant                 unwrapReplyVariant(const QDBusMessage& reply);
    void                                   asyncSystemCall(QDBusMessage msg, int timeoutMs, std::move_only_function<void(const QDBusMessage&)> onReply);

} // namespace loaf::udisks
