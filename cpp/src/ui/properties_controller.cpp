#include "properties_controller.hpp"

#include "qhash.h"
#include "qjsonarray.h"
#include "qjsondocument.h"
#include "qjsonobject.h"

namespace loaf {

    namespace {

        QString stripParenthetical(const QString& text) {
            const qsizetype paren = text.indexOf(QLatin1StringView(" ("));
            return paren >= 0 ? text.left(paren) : text;
        }

        QString stripParentheticalAndComma(const QString& text) {
            QString         out   = stripParenthetical(text);
            const qsizetype comma = out.indexOf(QLatin1Char(','));
            return comma >= 0 ? out.left(comma) : out;
        }

    } // namespace

    CPropertiesController::CPropertiesController(QObject* parent) : QObject(parent) {}

    void CPropertiesController::setMode(int value) {
        const int masked = value & 0777;
        if (mMode == masked)
            return;
        mMode = masked;
        Q_EMIT modeChanged();
        Q_EMIT permissionsStateChanged();
    }

    void CPropertiesController::setRecursive(bool value) {
        if (mRecursive == value)
            return;
        mRecursive = value;
        Q_EMIT recursiveChanged();
        Q_EMIT permissionsStateChanged();
    }

    QString CPropertiesController::octalModeText() const {
        return QString::number(mMode, 8).rightJustified(3, QLatin1Char('0'));
    }

    bool CPropertiesController::permissionsDirty() const {
        return mIsOwner && (mMode != mInitialMode || mRecursive);
    }

    void CPropertiesController::setChecksumLoading(bool loading) {
        if (mChecksumLoading == loading)
            return;
        mChecksumLoading = loading;
        Q_EMIT checksumsChanged();
    }

    void CPropertiesController::setCompareHash(const QString& hash) {
        if (mCompareHash == hash)
            return;
        mCompareHash = hash;
        Q_EMIT compareHashChanged();
        Q_EMIT checksumMatchChanged();
    }

    QString CPropertiesController::trimmedCompareHash() const {
        return mCompareHash.trimmed().toLower();
    }

    bool CPropertiesController::checksumMatches() const {
        const QString trimmed = trimmedCompareHash();
        if (trimmed.isEmpty())
            return false;
        return (!mMd5Text.isEmpty() && trimmed == mMd5Text) || (!mSha256Text.isEmpty() && trimmed == mSha256Text);
    }

    void CPropertiesController::resetForSelection() {
        mRecursive = false;
        mDetailGroups.clear();
        mMd5Text.clear();
        mSha256Text.clear();
        mChecksumError.clear();
        mChecksumLoading = false;
        mCompareHash.clear();
        mShortDirSize.clear();
        Q_EMIT recursiveChanged();
        Q_EMIT permissionsStateChanged();
        Q_EMIT detailsChanged();
        Q_EMIT checksumsChanged();
        Q_EMIT compareHashChanged();
        Q_EMIT checksumMatchChanged();
        Q_EMIT dirSizeChanged();
    }

    void CPropertiesController::applyInfoMap(const QVariantMap& infoMap) {
        const int rawBits = infoMap.value(QStringLiteral("mode_bits")).toInt();
        mInitialMode      = rawBits & 0777;
        mSpecialBits      = rawBits & 07000;
        mMode             = mInitialMode;
        mIsOwner          = infoMap.value(QStringLiteral("is_owner")).toBool();
        mShortFileSize    = stripParenthetical(infoMap.value(QStringLiteral("size_str")).toString());

        QString dev = infoMap.value(QStringLiteral("device")).toString();
        if (dev.startsWith(QLatin1StringView("/dev/")))
            dev.remove(0, 5);
        mDeviceShortName = dev;

        mIconSpec.clear();
        mHasIconSpec           = false;
        const QString specJson = infoMap.value(QStringLiteral("custom_icon_spec")).toString();
        if (!specJson.isEmpty()) {
            const QJsonDocument doc = QJsonDocument::fromJson(specJson.toUtf8());
            if (doc.isObject()) {
                mIconSpec    = doc.object().toVariantMap();
                mHasIconSpec = true;
            }
        }

        Q_EMIT modeChanged();
        Q_EMIT permissionsStateChanged();
        Q_EMIT infoChanged();
    }

    void CPropertiesController::applyDirSizeText(const QString& sizeText) {
        const QString next = stripParentheticalAndComma(sizeText);
        if (mShortDirSize == next)
            return;
        mShortDirSize = next;
        Q_EMIT dirSizeChanged();
    }

    void CPropertiesController::applyDetailsJson(const QString& json) {
        mDetailGroups.clear();
        const QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8());
        if (doc.isArray()) {
            QHash<QString, qsizetype> indexByCategory;
            for (const QJsonValue& val : doc.array()) {
                if (!val.isObject())
                    continue;
                const QJsonObject obj      = val.toObject();
                const QString     category = obj.value(QStringLiteral("category")).toString();
                const QVariantMap row{
                    {QStringLiteral("label"), obj.value(QStringLiteral("label")).toString()},
                    {QStringLiteral("value"), obj.value(QStringLiteral("value")).toString()},
                    {QStringLiteral("category"), category},
                };
                if (const auto it = indexByCategory.constFind(category); it != indexByCategory.cend()) {
                    QVariantMap  group = mDetailGroups.at(it.value()).toMap();
                    QVariantList rows  = group.value(QStringLiteral("rows")).toList();
                    rows.append(row);
                    group.insert(QStringLiteral("rows"), rows);
                    mDetailGroups[it.value()] = group;
                } else {
                    indexByCategory.insert(category, mDetailGroups.size());
                    mDetailGroups.append(QVariantMap{
                        {QStringLiteral("name"), category},
                        {QStringLiteral("rows"), QVariantList{row}},
                    });
                }
            }
        }
        Q_EMIT detailsChanged();
    }

    void CPropertiesController::applyChecksums(const QString& md5, const QString& sha256, const QString& error) {
        mChecksumLoading = false;
        mMd5Text         = md5;
        mSha256Text      = sha256;
        mChecksumError   = error;
        Q_EMIT checksumsChanged();
        Q_EMIT checksumMatchChanged();
    }

    void CPropertiesController::togglePermissionBit(int mask) {
        const int bit = mask & 0777;
        setMode((mMode & bit) != 0 ? (mMode & ~bit) : (mMode | bit));
    }

    int CPropertiesController::effectiveModeForApply() const {
        return (mMode & 0777) | mSpecialBits;
    }

} // namespace loaf
