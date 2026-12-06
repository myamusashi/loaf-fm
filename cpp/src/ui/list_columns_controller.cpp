#include "list_columns_controller.hpp"

#include "../core/settings_store.hpp"

#include "qcoreapplication.h"
#include "qjsonarray.h"
#include "qjsondocument.h"
#include "qjsonobject.h"

#include <algorithm>
#include <cmath>

namespace loaf {

    namespace {

        constexpr int      kMinColWidth     = 56;
        constexpr int      kMaxColWidth     = 480;
        constexpr int      kDefaultColWidth = 120;

        [[nodiscard]] bool isBuiltinColumnKey(const QString& key) {
            return key == QLatin1StringView("modified") || key == QLatin1StringView("type") || key == QLatin1StringView("size");
        }

        [[nodiscard]] std::vector<CListColumnsController::SColumnDef> builtinCatalog() {
            return {
                {QStringLiteral("modified"), QCoreApplication::translate("FilePane", "Date Modified"), QStringLiteral("Basic"), 150, true, true},
                {QStringLiteral("type"), QCoreApplication::translate("FilePane", "Type"), QStringLiteral("Basic"), 100, true, true},
                {QStringLiteral("size"), QCoreApplication::translate("FilePane", "Size"), QStringLiteral("Basic"), 80, true, false},
            };
        }

        [[nodiscard]] QVariantMap defaultWidthsMap() {
            return {
                {QStringLiteral("modified"), 150},
                {QStringLiteral("type"), 100},
                {QStringLiteral("size"), 80},
            };
        }

        [[nodiscard]] QStringList defaultVisibleList() {
            return {QStringLiteral("modified"), QStringLiteral("type"), QStringLiteral("size")};
        }

    } // namespace

    CListColumnsController::CListColumnsController(QObject* parent) :
        QObject(parent), mCatalog(builtinCatalog()), mColumnWidths(defaultWidthsMap()), mVisibleColumnKeys(defaultVisibleList()) {}

    void CListColumnsController::initialize(const QString& extraCatalogJson) {
        mCatalog                = builtinCatalog();
        const QJsonDocument doc = QJsonDocument::fromJson(extraCatalogJson.toUtf8());
        if (doc.isArray()) {
            const QJsonArray arr = doc.array();
            mCatalog.reserve(mCatalog.size() + static_cast<std::size_t>(arr.size()));
            for (const QJsonValue& val : arr) {
                if (!val.isObject())
                    continue;
                const QJsonObject obj = val.toObject();
                const QString     key = obj.value(QStringLiteral("key")).toString();
                if (key.isEmpty())
                    continue;
                SColumnDef def;
                def.key          = key;
                def.label        = obj.value(QStringLiteral("label")).toString(key);
                def.category     = obj.value(QStringLiteral("category")).toString();
                def.defaultWidth = std::clamp(obj.value(QStringLiteral("width")).toInt(kDefaultColWidth), kMinColWidth, kMaxColWidth);
                def.quick        = obj.value(QStringLiteral("quick")).toBool(false);
                def.defaultAsc   = obj.value(QStringLiteral("default_asc")).toBool(true);
                mCatalog.push_back(std::move(def));
            }
        }
        loadPersisted();
        emit columnsChanged();
    }

    int CListColumnsController::defaultColumnWidth(const QString& key) const {
        if (key == QLatin1StringView("modified"))
            return 150;
        if (key == QLatin1StringView("type"))
            return 100;
        if (key == QLatin1StringView("size"))
            return 80;
        if (const SColumnDef* def = findDef(key))
            return def->defaultWidth;
        return kDefaultColWidth;
    }

    int CListColumnsController::colWidth(const QString& key) const {
        bool      ok = false;
        const int v  = mColumnWidths.value(key).toInt(&ok);
        return (ok && v >= kMinColWidth) ? v : defaultColumnWidth(key);
    }

    void CListColumnsController::setColWidth(const QString& key, double width, bool persist) {
        const int clamped = std::clamp(static_cast<int>(std::lround(width)), kMinColWidth, kMaxColWidth);
        if (mColumnWidths.value(key).toInt() != clamped) {
            mColumnWidths.insert(key, clamped);
            emit columnsChanged();
        }
        if (persist)
            saveWidths();
    }

    void CListColumnsController::resetColWidth(const QString& key) {
        setColWidth(key, defaultColumnWidth(key), true);
    }

    void CListColumnsController::toggleColumn(const QString& key) {
        const qsizetype idx = mVisibleColumnKeys.indexOf(key);
        if (idx < 0)
            mVisibleColumnKeys.append(key);
        else
            mVisibleColumnKeys.removeAt(idx);
        saveVisibleColumns();
        emit columnsChanged();
    }

    void CListColumnsController::resetColumns() {
        mVisibleColumnKeys = defaultVisibleList();
        saveVisibleColumns();
        emit columnsChanged();
    }

    QVariantMap CListColumnsController::findColumnDef(const QString& key) const {
        const SColumnDef* def = findDef(key);
        return def != nullptr ? toVariantMap(*def) : QVariantMap{};
    }

    QVariantList CListColumnsController::filterColumns(const QString& category, const QString& query) const {
        const QString trimmed = query.trimmed().toLower();
        const bool    allCats = category.isEmpty() || category == QLatin1StringView("All");
        QVariantList  out;
        out.reserve(static_cast<qsizetype>(mCatalog.size()));
        for (const SColumnDef& def : mCatalog) {
            if (!allCats && def.category != category)
                continue;
            if (!trimmed.isEmpty() && !def.label.toLower().contains(trimmed) && !def.key.toLower().contains(trimmed))
                continue;
            out.append(toVariantMap(def));
        }
        return out;
    }

    bool CListColumnsController::isColumnVisible(const QString& key) const {
        return mVisibleColumnKeys.contains(key);
    }

    QVariantList CListColumnsController::activeHeaderColumns() const {
        QVariantList cols;
        cols.reserve(1 + mVisibleColumnKeys.size());
        cols.append(QVariantMap{
            {QStringLiteral("key"), QStringLiteral("name")},
            {QStringLiteral("label"), QCoreApplication::translate("FilePane", "Name")},
            {QStringLiteral("fill"), true},
            {QStringLiteral("width"), 100},
            {QStringLiteral("defaultAsc"), true},
        });
        for (const QString& key : mVisibleColumnKeys) {
            const SColumnDef* def = findDef(key);
            if (def == nullptr)
                continue;
            cols.append(QVariantMap{
                {QStringLiteral("key"), def->key},
                {QStringLiteral("label"), def->label},
                {QStringLiteral("fill"), false},
                {QStringLiteral("width"), colWidth(def->key)},
                {QStringLiteral("defaultAsc"), def->defaultAsc},
            });
        }
        return cols;
    }

    QVariantList CListColumnsController::activeOptionalColumns() const {
        QVariantList cols;
        cols.reserve(mVisibleColumnKeys.size());
        for (const QString& key : mVisibleColumnKeys) {
            const SColumnDef* def = findDef(key);
            if (def == nullptr)
                continue;
            cols.append(QVariantMap{
                {QStringLiteral("key"), def->key},
                {QStringLiteral("width"), colWidth(def->key)},
            });
        }
        return cols;
    }

    QVariantList CListColumnsController::allOptionalColumns() const {
        QVariantList out;
        out.reserve(static_cast<qsizetype>(mCatalog.size()));
        for (const SColumnDef& def : mCatalog)
            out.append(toVariantMap(def));
        return out;
    }

    QString CListColumnsController::extraColumnsJson() const {
        QJsonArray arr;
        for (const QString& key : mVisibleColumnKeys) {
            if (!isBuiltinColumnKey(key))
                arr.append(key);
        }
        return QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact));
    }

    const CListColumnsController::SColumnDef* CListColumnsController::findDef(const QString& key) const {
        for (const SColumnDef& def : mCatalog) {
            if (def.key == key)
                return &def;
        }
        return nullptr;
    }

    QVariantMap CListColumnsController::toVariantMap(const SColumnDef& def) {
        return {
            {QStringLiteral("key"), def.key},           {QStringLiteral("label"), def.label},
            {QStringLiteral("category"), def.category}, {QStringLiteral("width"), def.defaultWidth},
            {QStringLiteral("quick"), def.quick},       {QStringLiteral("default_asc"), def.defaultAsc},
        };
    }

    void CListColumnsController::loadPersisted() {
        mColumnWidths               = defaultWidthsMap();
        const std::string rawWidths = CSettingsStore::get("listColumnWidths").value_or(std::string{});
        if (!rawWidths.empty()) {
            const QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromStdString(rawWidths));
            if (doc.isObject()) {
                const QJsonObject obj = doc.object();
                for (auto it = obj.begin(); it != obj.end(); ++it) {
                    const double n = it.value().toDouble(0.0);
                    if (n >= kMinColWidth && n <= kMaxColWidth)
                        mColumnWidths.insert(it.key(), static_cast<int>(std::lround(n)));
                }
            }
        }

        mVisibleColumnKeys           = defaultVisibleList();
        const std::string rawVisible = CSettingsStore::get("listVisibleColumns").value_or(std::string{});
        if (!rawVisible.empty()) {
            const QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromStdString(rawVisible));
            if (doc.isArray()) {
                QStringList      parsed;
                const QJsonArray arr = doc.array();
                parsed.reserve(arr.size());
                for (const QJsonValue& val : arr)
                    parsed.append(val.toString());
                mVisibleColumnKeys = std::move(parsed);
            }
        }
    }

    void CListColumnsController::saveWidths() const {
        const QJsonObject obj = QJsonObject::fromVariantMap(mColumnWidths);
        CSettingsStore::set("listColumnWidths", QJsonDocument(obj).toJson(QJsonDocument::Compact).toStdString());
    }

    void CListColumnsController::saveVisibleColumns() const {
        QJsonArray arr;
        for (const QString& key : mVisibleColumnKeys)
            arr.append(key);
        CSettingsStore::set("listVisibleColumns", QJsonDocument(arr).toJson(QJsonDocument::Compact).toStdString());
    }

} // namespace loaf
