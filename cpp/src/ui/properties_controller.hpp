#pragma once

#include "qobject.h"
#include "qstring.h"
#include "qstringlist.h"
#include "qvariant.h"

namespace loaf {

    // State and pure domain helpers for PropertiesDialog (POSIX bitmasks, metadata grouping, checksum verification).
    // Ownership: QML-parented when instantiated inside PropertiesDialog, or C++-parented in tests.
    class CPropertiesController : public QObject {
        Q_OBJECT

        Q_PROPERTY(int mode READ mode WRITE setMode NOTIFY modeChanged)
        Q_PROPERTY(bool recursive READ recursive WRITE setRecursive NOTIFY recursiveChanged)
        Q_PROPERTY(QString octalModeText READ octalModeText NOTIFY modeChanged)
        Q_PROPERTY(bool permissionsDirty READ permissionsDirty NOTIFY permissionsStateChanged)
        Q_PROPERTY(QVariantList detailGroups READ detailGroups NOTIFY detailsChanged)
        Q_PROPERTY(QString md5Text READ md5Text NOTIFY checksumsChanged)
        Q_PROPERTY(QString sha256Text READ sha256Text NOTIFY checksumsChanged)
        Q_PROPERTY(QString checksumError READ checksumError NOTIFY checksumsChanged)
        Q_PROPERTY(bool checksumLoading READ checksumLoading WRITE setChecksumLoading NOTIFY checksumsChanged)
        Q_PROPERTY(QString compareHash READ compareHash WRITE setCompareHash NOTIFY compareHashChanged)
        Q_PROPERTY(QString trimmedCompareHash READ trimmedCompareHash NOTIFY compareHashChanged)
        Q_PROPERTY(bool checksumMatches READ checksumMatches NOTIFY checksumMatchChanged)
        Q_PROPERTY(QString shortFileSize READ shortFileSize NOTIFY infoChanged)
        Q_PROPERTY(QString shortDirSize READ shortDirSize NOTIFY dirSizeChanged)
        Q_PROPERTY(QString deviceShortName READ deviceShortName NOTIFY infoChanged)
        Q_PROPERTY(QVariantMap iconSpec READ iconSpec NOTIFY infoChanged)
        Q_PROPERTY(bool hasIconSpec READ hasIconSpec NOTIFY infoChanged)

      public:
        explicit CPropertiesController(QObject* parent = nullptr);

        [[nodiscard]] int mode() const {
            return mMode;
        }
        void               setMode(int value);

        [[nodiscard]] bool recursive() const {
            return mRecursive;
        }
        void                       setRecursive(bool value);

        [[nodiscard]] QString      octalModeText() const;
        [[nodiscard]] bool         permissionsDirty() const;
        [[nodiscard]] QVariantList detailGroups() const {
            return mDetailGroups;
        }
        [[nodiscard]] QString md5Text() const {
            return mMd5Text;
        }
        [[nodiscard]] QString sha256Text() const {
            return mSha256Text;
        }
        [[nodiscard]] QString checksumError() const {
            return mChecksumError;
        }
        [[nodiscard]] bool checksumLoading() const {
            return mChecksumLoading;
        }
        void                  setChecksumLoading(bool loading);

        [[nodiscard]] QString compareHash() const {
            return mCompareHash;
        }
        void                  setCompareHash(const QString& hash);
        [[nodiscard]] QString trimmedCompareHash() const;
        [[nodiscard]] bool    checksumMatches() const;

        [[nodiscard]] QString shortFileSize() const {
            return mShortFileSize;
        }
        [[nodiscard]] QString shortDirSize() const {
            return mShortDirSize;
        }
        [[nodiscard]] QString deviceShortName() const {
            return mDeviceShortName;
        }
        [[nodiscard]] QVariantMap iconSpec() const {
            return mIconSpec;
        }
        [[nodiscard]] bool hasIconSpec() const {
            return mHasIconSpec;
        }

        Q_INVOKABLE void              resetForSelection();
        Q_INVOKABLE void              applyInfoMap(const QVariantMap& infoMap);
        Q_INVOKABLE void              applyDirSizeText(const QString& sizeText);
        Q_INVOKABLE void              applyDetailsJson(const QString& json);
        Q_INVOKABLE void              applyChecksums(const QString& md5, const QString& sha256, const QString& error);
        Q_INVOKABLE void              togglePermissionBit(int mask);
        [[nodiscard]] Q_INVOKABLE int effectiveModeForApply() const;

      Q_SIGNALS:
        void modeChanged();
        void recursiveChanged();
        void permissionsStateChanged();
        void detailsChanged();
        void checksumsChanged();
        void compareHashChanged();
        void checksumMatchChanged();
        void infoChanged();
        void dirSizeChanged();

      private:
        int          mMode        = 0;
        int          mInitialMode = 0;
        int          mSpecialBits = 0;
        bool         mIsOwner     = false;
        bool         mRecursive   = false;
        QVariantList mDetailGroups;
        QString      mMd5Text;
        QString      mSha256Text;
        QString      mChecksumError;
        bool         mChecksumLoading = false;
        QString      mCompareHash;
        QString      mShortFileSize;
        QString      mShortDirSize;
        QString      mDeviceShortName;
        QVariantMap  mIconSpec;
        bool         mHasIconSpec = false;
    };

} // namespace loaf
