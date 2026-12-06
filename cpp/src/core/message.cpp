#include "message.hpp"

#include "qjsonarray.h"
#include "qjsondocument.h"

#include <array>
#include <meta>
#include <string_view>

namespace loaf {

    namespace {

        consteval std::string_view wireKeyForIdentifier(std::string_view ident) {
            std::string out;
            out.reserve(ident.size() + 4);
            bool seenFirstWord = false;
            for (std::size_t i = 0; i < ident.size(); ++i) {
                const char ch = ident[i];
                if (ch >= 'A' && ch <= 'Z') {
                    if (i > 0) {
                        if (!seenFirstWord) {
                            out.push_back('.');
                            seenFirstWord = true;
                        } else {
                            out.push_back('-');
                        }
                    }
                    out.push_back(static_cast<char>(ch + ('a' - 'A')));
                } else {
                    out.push_back(ch);
                }
            }
            return std::string_view(std::define_static_string(out));
        }

        constexpr std::size_t kMessageKeyCount = std::meta::enumerators_of(^^EMessageKey).size();

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wshadow"
        consteval std::array<std::string_view, kMessageKeyCount> buildWireKeyTable() {
            std::array<std::string_view, kMessageKeyCount> table{};
            template for (constexpr auto enumerator : std::define_static_array(std::meta::enumerators_of(^^EMessageKey))) {
                constexpr auto idx = static_cast<std::size_t>(std::meta::extract<EMessageKey>(enumerator));
                static_assert(idx < kMessageKeyCount);
                table[idx] = wireKeyForIdentifier(std::meta::identifier_of(enumerator));
            }
            return table;
        }
#pragma GCC diagnostic pop

        constexpr auto kWireKeys = buildWireKeyTable();

    } // namespace

    std::string_view messageKeyView(EMessageKey key) {
        const auto idx = static_cast<std::size_t>(key);
        if (idx < kWireKeys.size())
            return kWireKeys[idx];
        return {};
    }

    std::string messageKeyToString(EMessageKey key) {
        return std::string(messageKeyView(key));
    }

    std::vector<std::string> allMessageKeyStrings() {
        std::vector<std::string> out;
        out.reserve(kWireKeys.size());
        for (const std::string_view key : kWireKeys)
            out.emplace_back(key);
        return out;
    }

    SMessage SMessage::key(EMessageKey key) {
        SMessage msg;
        msg.keyId = key;
        return msg;
    }

    SMessage SMessage::raw(std::string text) {
        SMessage msg;
        msg.isRaw   = true;
        msg.rawText = std::move(text);
        return msg;
    }

    SMessage SMessage::list(std::vector<SMessage> items) {
        SMessage msg = SMessage::key(EMessageKey::ListJoin);
        for (auto& item : items)
            msg.nested(std::move(item));
        return msg;
    }

    SMessage&& SMessage::text(std::string value) && {
        if (!isRaw)
            args.emplace_back(std::move(value));
        return std::move(*this);
    }

    SMessage&& SMessage::count(std::size_t value) && {
        if (!isRaw)
            args.emplace_back(value);
        return std::move(*this);
    }

    SMessage&& SMessage::nested(SMessage value) && {
        if (!isRaw)
            args.emplace_back(std::make_shared<SMessage>(std::move(value)));
        return std::move(*this);
    }

    SMessage& SMessage::text(std::string value) & {
        if (!isRaw)
            args.emplace_back(std::move(value));
        return *this;
    }

    SMessage& SMessage::count(std::size_t value) & {
        if (!isRaw)
            args.emplace_back(value);
        return *this;
    }

    SMessage& SMessage::nested(SMessage value) & {
        if (!isRaw)
            args.emplace_back(std::make_shared<SMessage>(std::move(value)));
        return *this;
    }

    QJsonObject SMessage::toJsonObject() const {
        QJsonObject obj;
        if (isRaw) {
            obj.insert(QStringLiteral("raw"), QString::fromStdString(rawText));
            obj.insert(QStringLiteral("v"), static_cast<int>(version));
            return obj;
        }

        if (!args.empty()) {
            QJsonArray arr;
            for (const auto& arg : args) {
                if (const auto* str = std::get_if<std::string>(&arg))
                    arr.append(QString::fromStdString(*str));
                else if (const auto* cnt = std::get_if<std::size_t>(&arg))
                    arr.append(QString::number(static_cast<qulonglong>(*cnt)));
                else if (const auto* sub = std::get_if<std::shared_ptr<SMessage>>(&arg))
                    arr.append((*sub)->toJsonObject());
            }
            obj.insert(QStringLiteral("args"), arr);
        }
        const std::string_view wireKey = messageKeyView(keyId);
        obj.insert(QStringLiteral("key"), QString::fromUtf8(wireKey.data(), static_cast<qsizetype>(wireKey.size())));
        obj.insert(QStringLiteral("v"), static_cast<int>(version));
        return obj;
    }

    std::string SMessage::toJsonString() const {
        return QJsonDocument(toJsonObject()).toJson(QJsonDocument::Compact).toStdString();
    }

    QString SMessage::toQString() const {
        return QString::fromUtf8(QJsonDocument(toJsonObject()).toJson(QJsonDocument::Compact));
    }

} // namespace loaf
