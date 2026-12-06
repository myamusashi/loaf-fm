#include "context_menu_controller.hpp"

#include "../core/settings_store.hpp"

#include "qhash.h"
#include "qjsonarray.h"
#include "qjsondocument.h"

#include <algorithm>
#include <array>

namespace loaf {

    namespace {

        constexpr std::string_view                 kOrderSettingKey = "contextMenuOrder";

        constexpr std::array<QLatin1StringView, 7> kMinimalHiddenKeys = {
            QLatin1StringView("open"),       QLatin1StringView("cut"),    QLatin1StringView("copy"),
            QLatin1StringView("paste"),      QLatin1StringView("delete"), QLatin1StringView("permanent_delete"),
            QLatin1StringView("select_all"),
        };

        bool isMinimalHidden(const QString& itemKey) {
            for (const QLatin1StringView key : kMinimalHiddenKeys) {
                if (itemKey == key)
                    return true;
            }
            return false;
        }

        QHash<QString, int> buildOrderRank(const QStringList& savedOrder) {
            QHash<QString, int> rank;
            rank.reserve(savedOrder.size());
            for (qsizetype i = 0; i < savedOrder.size(); ++i)
                rank.insert(savedOrder.at(i), static_cast<int>(i));
            return rank;
        }

    } // namespace

    CContextMenuController::CContextMenuController(QObject* parent) : QObject(parent) {}

    bool CContextMenuController::shouldIncludeAction(const QString& itemKey, const QString& mode, const QVariantMap& disabledItems) const {
        if (itemKey.isEmpty())
            return true;
        if (mode == QLatin1StringView("minimal"))
            return !isMinimalHidden(itemKey);
        if (mode == QLatin1StringView("custom"))
            return !disabledItems.value(itemKey).toBool();
        return true;
    }

    QStringList CContextMenuController::savedActionOrder() const {
        const auto raw = CSettingsStore::get(kOrderSettingKey);
        if (!raw.has_value() || raw->empty())
            return {};
        const QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromRawData(raw->data(), static_cast<qsizetype>(raw->size())));
        if (!doc.isArray())
            return {};
        QStringList      out;
        const QJsonArray arr = doc.array();
        out.reserve(arr.size());
        for (const QJsonValue& value : arr) {
            if (value.isString())
                out.append(value.toString());
        }
        return out;
    }

    void CContextMenuController::saveActionOrder(const QStringList& orderIds) const {
        QJsonArray arr;
        for (const QString& id : orderIds)
            arr.append(id);
        CSettingsStore::set(kOrderSettingKey, QJsonDocument(arr).toJson(QJsonDocument::Compact).toStdString());
    }

    void CContextMenuController::resetActionOrder() const {
        CSettingsStore::set(kOrderSettingKey, "[]");
    }

    QList<int> CContextMenuController::filterAndOrderIndices(const QStringList& itemKeys, const QString& mode, const QVariantMap& disabledItems) const {
        QList<int> indices;
        indices.reserve(itemKeys.size());
        for (qsizetype i = 0; i < itemKeys.size(); ++i) {
            if (shouldIncludeAction(itemKeys.at(i), mode, disabledItems))
                indices.append(static_cast<int>(i));
        }

        const QStringList saved = savedActionOrder();
        if (saved.isEmpty())
            return indices;

        const QHash<QString, int> rank = buildOrderRank(saved);
        std::ranges::stable_sort(indices, [&](int a, int b) {
            const int ra = itemKeys.at(a).isEmpty() ? -1 : rank.value(itemKeys.at(a), -1);
            const int rb = itemKeys.at(b).isEmpty() ? -1 : rank.value(itemKeys.at(b), -1);
            if (ra == -1 && rb == -1)
                return false;
            if (ra == -1)
                return false;
            if (rb == -1)
                return true;
            return ra < rb;
        });
        return indices;
    }

    QVariantList CContextMenuController::orderActions(const QVariantList& baseActions) const {
        const QStringList saved = savedActionOrder();
        if (saved.isEmpty())
            return baseActions;

        QVariantList              ordered = baseActions;
        const QHash<QString, int> rank    = buildOrderRank(saved);
        std::ranges::stable_sort(ordered, [&](const QVariant& a, const QVariant& b) {
            const QString idA = a.toMap().value(QStringLiteral("id")).toString();
            const QString idB = b.toMap().value(QStringLiteral("id")).toString();
            const int     ra  = rank.value(idA, -1);
            const int     rb  = rank.value(idB, -1);
            if (ra == -1 && rb == -1)
                return false;
            if (ra == -1)
                return false;
            if (rb == -1)
                return true;
            return ra < rb;
        });
        return ordered;
    }

} // namespace loaf
