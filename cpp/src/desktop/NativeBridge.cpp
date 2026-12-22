#include "NativeBridge.hpp"

#include "../core/SettingsStore.hpp"
#include "../core/Util.hpp"
#include "AppDbusService.hpp"
#include "ClipboardService.hpp"
#include "InputEventFilter.hpp"
#include "portal/Service.hpp"

#include "qcoreapplication.h"
#include "qcryptographichash.h"
#include "qfile.h"
#include "qfileinfo.h"
#include "qfont.h"
#include "qfontdatabase.h"
#include "qguiapplication.h"
#include "qhash.h"
#include "qjsonarray.h"
#include "qjsondocument.h"
#include "qjsonobject.h"
#include "qlocale.h"
#include "qloggingcategory.h"
#include "qmimedatabase.h"
#include "qpointer.h"
#include "qqmlapplicationengine.h"
#include "qqmlengine.h"
#include "qquickwindow.h"
#include "qtimer.h"
#include "qtranslator.h"
#include "qurl.h"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <system_error>
#include <unistd.h>

namespace loaf {

    namespace {

        Q_LOGGING_CATEGORY(lcNative, "loaf.native")

        constexpr std::size_t kMaxPendingOpens = 64;

        QString               gPendingLanguage;
        QTranslator*          gTranslator  = nullptr;
        bool                  gAlphaBuffer = false;

        bool                  loadTranslatorForLanguage(const QString& language) {
            if (!QCoreApplication::instance())
                return false;
            if (gTranslator) {
                QCoreApplication::removeTranslator(gTranslator);
                delete gTranslator;
                gTranslator = nullptr;
            }
            const QString lang = language.trimmed();
            QStringList   candidates;
            if (!lang.isEmpty()) {
                candidates << lang;
                const qsizetype sep = lang.indexOf(QLatin1Char('_'));
                if (sep > 0)
                    candidates << lang.left(sep);
            } else {
                const QLocale sys = QLocale::system();
                candidates << sys.name();
                for (const QString& ui : sys.uiLanguages())
                    candidates << ui.trimmed().replace(QLatin1Char('-'), QLatin1Char('_'));
            }

            auto* translator = new QTranslator(QCoreApplication::instance());
            for (const QString& code : candidates) {
                if (translator->load(QStringLiteral(":/i18n/loaf_%1.qm").arg(code))) {
                    QCoreApplication::installTranslator(translator);
                    gTranslator = translator;
                    return true;
                }
            }
            delete translator;
            return false;
        }

    } // namespace

    CNativeBridge::CNativeBridge(QObject* parent) :
        QObject(parent), mIsAdmin(::geteuid() == 0), mAlphaBuffer(gAlphaBuffer), mDbusService(new CAppDbusService(this)), mClipboard(new CClipboardService(this)),
        mDispatcher(this) {
        connect(mClipboard, &CClipboardService::changed, this, &CNativeBridge::clipboardChanged);
        connect(mDbusService, &CAppDbusService::openRequested, this, &CNativeBridge::queueOpen);
        connect(mDbusService, &CAppDbusService::mtpDevicesChanged, this, &CNativeBridge::mtpDevicesChanged);
    }

    CNativeBridge::~CNativeBridge() {
        mDispatcher.invalidate();
    }

    CNativeBridge* CNativeBridge::instance() {
        static QPointer<CNativeBridge> sInstance;
        if (!sInstance) {
            auto* obj = new CNativeBridge(QCoreApplication::instance());
            QQmlEngine::setObjectOwnership(obj, QQmlEngine::CppOwnership);
            sInstance = obj;
        }
        return sInstance.data();
    }

    CNativeBridge* CNativeBridge::create(QQmlEngine* qmlEngine, QJSEngine* jsEngine) {
        (void)qmlEngine;
        (void)jsEngine;
        return instance();
    }

    bool CNativeBridge::softwareRendering() const {
        if (QQuickWindow::graphicsApi() == QSGRendererInterface::Software)
            return true;
        const QByteArray backend = qgetenv("QT_QUICK_BACKEND");
        return backend == "software" || backend == "softwarecontext";
    }

    QStringList CNativeBridge::decodeOpenPaths(const QStringList& rawPaths) {
        return CAppDbusService::decodeOpenPaths(rawPaths);
    }

    void CNativeBridge::configureStartup(const QStringList& initialPaths, const QString& startupMode, bool noDbusService, bool portalOnly, QQmlApplicationEngine* engine) {
        mEngine          = engine;
        mStartupMode     = CAppDbusService::sanitizeOpenMode(startupMode);
        mPortalOnly      = portalOnly;
        mStartupConsumed = false;
        mPendingQueue.clear();
        const QStringList decoded = decodeOpenPaths(initialPaths);
        if (!decoded.isEmpty())
            mPendingQueue.push_back(SPendingOpen{decoded, mStartupMode});
        mAlphaBuffer = gAlphaBuffer;

        if (mPortalOnly)
            QGuiApplication::setQuitOnLastWindowClosed(false);

        loadTranslatorForLanguage(gPendingLanguage);

        if (mInputFilter == nullptr && QCoreApplication::instance() != nullptr) {
            mInputFilter = new CInputEventFilter(this);
            mInputFilter->setScrollStrength(mScrollStrength);
            mInputFilter->setAnimate(mAnimate);
            QObject::connect(mInputFilter, &CInputEventFilter::ctrlScroll, this, &CNativeBridge::ctrlScroll);
            QObject::connect(mInputFilter, &CInputEventFilter::spacePressed, this, &CNativeBridge::spacePressed);
            QObject::connect(mInputFilter, &CInputEventFilter::spaceReleased, this, &CNativeBridge::spaceReleased);
            QCoreApplication::instance()->installEventFilter(mInputFilter);
        }

        if (!noDbusService) {
            mDbusService->registerServices();
            if (mPortal == nullptr) {
                mPortal = new CPortalService(this);
                mPortal->setPortalOnly(mPortalOnly);
                QObject::connect(mPortal, &CPortalService::pickerRequested, this, &CNativeBridge::pickerRequested);
                QObject::connect(mPortal, &CPortalService::pickerDismissed, this, &CNativeBridge::pickerDismissed);
                if (!mPortal->registerService()) {
                    if (mPortalOnly) {
                        qCWarning(lcNative) << "could not register org.freedesktop.impl.portal.desktop.loaf on session D-Bus";
                        if (QCoreApplication::instance() != nullptr)
                            QTimer::singleShot(0, QCoreApplication::instance(), &QCoreApplication::quit);
                    } else {
                        qCWarning(lcNative) << "another backend already owns org.freedesktop.impl.portal.desktop.loaf";
                    }
                }
            }
        }

        mDbusService->connectMtpSignals();
    }

    bool CNativeBridge::forwardToRunningInstance(const QStringList& paths, const QString& mode) {
        return CAppDbusService::forwardToRunningInstance(paths, mode);
    }

    void CNativeBridge::setApplicationIdentity(const QString& version, const QString& windowClass) {
        const QString cls = windowClass.trimmed();
        QCoreApplication::setApplicationName(cls.isEmpty() || cls == QLatin1StringView("loaf") ? QStringLiteral("Loaf") : cls);
        QCoreApplication::setApplicationVersion(version);
        QGuiApplication::setDesktopFileName(cls.isEmpty() ? QStringLiteral("loaf") : cls);

        const std::string bgOpacityStr = CSettingsStore::getOr("backgroundOpacity", "1.0");
        bool              ok           = false;
        const double      bgOpacity    = QString::fromStdString(bgOpacityStr).toDouble(&ok);
        gAlphaBuffer                   = ok && std::isfinite(bgOpacity) && bgOpacity < 0.999;
        if (gAlphaBuffer)
            QQuickWindow::setDefaultAlphaBuffer(true);
    }

    void CNativeBridge::setApplicationLanguage(const QString& language) {
        gPendingLanguage = language.trimmed();
        if (QCoreApplication::instance() != nullptr)
            (void)applyLanguage(gPendingLanguage, instance()->mEngine);
    }

    bool CNativeBridge::applyLanguage(const QString& language, QQmlApplicationEngine* engine) {
        gPendingLanguage = language.trimmed();
        const bool ok    = loadTranslatorForLanguage(gPendingLanguage);
        if (engine)
            engine->retranslate();
        return ok;
    }

    QString CNativeBridge::languagesJson() {
        QFile file(QStringLiteral(":/loaf/settings/languages.json"));
        if (!file.open(QIODevice::ReadOnly))
            return QStringLiteral("[]");
        const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
        if (!doc.isArray())
            return QStringLiteral("[]");

        QJsonArray available;
        for (const QJsonValue& val : doc.array()) {
            const QJsonObject obj  = val.toObject();
            const QString     code = obj.contains(QStringLiteral("value")) ? obj.value(QStringLiteral("value")).toString() : obj.value(QStringLiteral("code")).toString();
            if (code.isEmpty() || QFile::exists(QStringLiteral(":/i18n/loaf_%1.qm").arg(code)))
                available.append(obj);
        }
        return QString::fromUtf8(QJsonDocument(available).toJson(QJsonDocument::Compact));
    }

    void CNativeBridge::setScrollStrength(double value) {
        const double clamped = std::clamp(value, 1.0, 100.0);
        if (std::abs(mScrollStrength - clamped) < 1e-6)
            return;
        mScrollStrength = clamped;
        if (mInputFilter != nullptr)
            mInputFilter->setScrollStrength(clamped);
        emit scrollStrengthChanged();
    }

    void CNativeBridge::setAnimate(bool value) {
        if (mAnimate == value)
            return;
        mAnimate = value;
        if (mInputFilter != nullptr)
            mInputFilter->setAnimate(value);
        emit animateChanged();
    }

    QStringList CNativeBridge::takePendingOpen() {
        mStartupConsumed = true;
        QStringList allPaths;
        while (!mPendingQueue.empty()) {
            allPaths.append(mPendingQueue.front().paths);
            mPendingQueue.pop_front();
        }
        return allPaths;
    }

    void CNativeBridge::queueOpen(const QStringList& paths, const QString& mode) {
        const QStringList decoded  = decodeOpenPaths(paths);
        const QString     safeMode = CAppDbusService::sanitizeOpenMode(mode);
        if (!mStartupConsumed) {
            if (mPendingQueue.size() < kMaxPendingOpens)
                mPendingQueue.push_back(SPendingOpen{decoded, safeMode});
        }
        emit openRequested(decoded, safeMode);
    }

    void CNativeBridge::setClipboardFiles(const QStringList& paths, bool cut) {
        mClipboard->setFiles(paths, cut);
    }

    QVariantMap CNativeBridge::clipboardFiles() {
        return mClipboard->files();
    }

    bool CNativeBridge::clipboardHasFiles() {
        return mClipboard->hasFiles();
    }

    void CNativeBridge::setClipboardText(const QString& text) {
        mClipboard->setText(text);
    }

    void CNativeBridge::clearClipboardIfOurs() {
        mClipboard->clearIfOurs();
    }

    namespace {

        QMimeDatabase& mimeDatabase() {
            static QMimeDatabase db;
            return db;
        }

    } // namespace

    QString CNativeBridge::mimeType(const QString& path) const {
        return mimeDatabase().mimeTypeForFile(path).name();
    }

    QString CNativeBridge::mimeComment(const QString& path) const {
        return mimeDatabase().mimeTypeForFile(path).comment();
    }

    bool CNativeBridge::fileExists(const QString& path) const {
        return QFileInfo::exists(path);
    }

    bool CNativeBridge::isDirectory(const QString& path) const {
        return QFileInfo(path).isDir();
    }

    bool CNativeBridge::isWritable(const QString& path) const {
        return QFileInfo(path).isWritable();
    }

    QString CNativeBridge::systemFontFamily() const {
        return QFontDatabase::systemFont(QFontDatabase::GeneralFont).family();
    }

    void CNativeBridge::setApplicationFont(const QString& family, int weight) {
        QFont font = QFontDatabase::systemFont(QFontDatabase::GeneralFont);
        if (!family.isEmpty())
            font.setFamily(family);
        if (weight > 0)
            font.setWeight(static_cast<QFont::Weight>(std::clamp(weight, 100, 900)));
        QGuiApplication::setFont(font);
    }

    QStringList CNativeBridge::systemFontFamilies() const {
        return QFontDatabase::families();
    }

    QStringList CNativeBridge::monospaceFontFamilies() const {
        QStringList out;
        for (const QString& fam : QFontDatabase::families()) {
            if (QFontDatabase::isFixedPitch(fam))
                out.append(fam);
        }
        return out;
    }

    void CNativeBridge::computeChecksums(const QString& path) {
        const auto token = mDispatcher.token();
        runBulk([this, token, path](std::stop_token stopToken) {
            const QByteArray rawPath = path.toUtf8();
            CScopedFd        fd(::open(rawPath.constData(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC));
            if (!fd.isValid()) {
                const QString err = QString::fromStdString(std::generic_category().message(errno));
                CGuiDispatcher::post(token, [this, path, err]() { emit checksumsReady(path, QString{}, QString{}, err); });
                return;
            }
            struct stat st{};
            if (::fstat(fd.get(), &st) != 0 || !S_ISREG(st.st_mode)) {
                const QString err = QStringLiteral("Not a regular file");
                CGuiDispatcher::post(token, [this, path, err]() { emit checksumsReady(path, QString{}, QString{}, err); });
                return;
            }
            QCryptographicHash    md5(QCryptographicHash::Md5);
            QCryptographicHash    sha256(QCryptographicHash::Sha256);
            QByteArray            buf(64 * 1024, Qt::Uninitialized);
            std::size_t           bytesSinceYield     = 0;
            constexpr std::size_t kChecksumYieldBytes = 4U * 1024U * 1024U;
            for (;;) {
                if (stopToken.stop_requested())
                    return;
                const ssize_t n = ::read(fd.get(), buf.data(), static_cast<std::size_t>(buf.size()));
                if (n < 0) {
                    if (errno == EINTR)
                        continue;
                    const QString err = QString::fromStdString(std::generic_category().message(errno));
                    CGuiDispatcher::post(token, [this, path, err]() { emit checksumsReady(path, QString{}, QString{}, err); });
                    return;
                }
                if (n == 0)
                    break;
                const QByteArrayView chunk(buf.constData(), static_cast<qsizetype>(n));
                md5.addData(chunk);
                sha256.addData(chunk);
                bytesSinceYield += static_cast<std::size_t>(n);
                if (bytesSinceYield >= kChecksumYieldBytes) {
                    bytesSinceYield = 0;
                    yieldToInteractive();
                }
            }
            if (stopToken.stop_requested())
                return;
            const QString md5Hex    = QString::fromLatin1(md5.result().toHex());
            const QString sha256Hex = QString::fromLatin1(sha256.result().toHex());
            CGuiDispatcher::post(token, [this, path, md5Hex, sha256Hex]() { emit checksumsReady(path, md5Hex, sha256Hex, QString{}); });
        });
    }

    void CNativeBridge::cancelScrollAnimation() {
        if (mInputFilter != nullptr)
            mInputFilter->cancelScrollAnimation();
    }

    int CNativeBridge::dropButtons() const {
        if (mInputFilter != nullptr && mInputFilter->dropButtons() != 0)
            return mInputFilter->dropButtons();
        return static_cast<int>(QGuiApplication::mouseButtons());
    }

    int CNativeBridge::dropModifiers() const {
        if (mInputFilter != nullptr && mInputFilter->dropModifiers() != 0)
            return mInputFilter->dropModifiers();
        return static_cast<int>(QGuiApplication::keyboardModifiers());
    }

    void CNativeBridge::setPickerTransient(QObject* window, const QString& parentWindow, bool modal) {
        auto* w = qobject_cast<QWindow*>(window);
        if (w == nullptr)
            return;
        if (parentWindow.startsWith(QLatin1StringView("x11:")) && QGuiApplication::platformName() == QLatin1StringView("xcb")) {
            bool             ok  = false;
            const qulonglong wid = parentWindow.mid(4).toULongLong(&ok, 16);
            if (ok && wid != 0) {
                if (QWindow* foreign = QWindow::fromWinId(static_cast<WId>(wid))) {
                    foreign->setParent(w);
                    w->setTransientParent(foreign);
                }
            }
        }
        if (modal)
            w->setModality(Qt::ApplicationModal);
    }

    void CNativeBridge::respondPicker(const QString& handle, uint code, const QString& resultsJson) {
        if (mPortal != nullptr)
            mPortal->respond(handle, code, resultsJson);
    }

    namespace {

        struct SPhosphorGlyphCache {
            QHash<QString, QString> map;
            QStringList             sortedNames;
        };

        const SPhosphorGlyphCache& phosphorGlyphCache() {
            static const SPhosphorGlyphCache cache = []() {
                SPhosphorGlyphCache c;
                QFile               f(QStringLiteral(":/loaf/phosphor_glyphs.json"));
                if (!f.open(QIODevice::ReadOnly))
                    return c;
                const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
                if (!doc.isObject())
                    return c;
                const QJsonObject obj = doc.object();
                c.map.reserve(obj.size());
                c.sortedNames.reserve(obj.size());
                for (auto it = obj.constBegin(); it != obj.constEnd(); ++it) {
                    const QString val = it.value().toString();
                    if (!val.isEmpty()) {
                        c.map.insert(it.key(), val);
                        c.sortedNames.append(it.key());
                    }
                }
                c.sortedNames.sort();
                return c;
            }();
            return cache;
        }

    } // namespace

    QString CNativeBridge::phosphorGlyph(const QString& name) const {
        return phosphorGlyphCache().map.value(name);
    }

    QStringList CNativeBridge::phosphorGlyphNames() const {
        return phosphorGlyphCache().sortedNames;
    }

    QString CNativeBridge::fileUri(const QString& path) const {
        if (path.startsWith(QLatin1StringView("mtp://")) || path.startsWith(QLatin1StringView("adb://")) || path.startsWith(QLatin1StringView("file://")))
            return path;
        return QUrl::fromLocalFile(path).toString(QUrl::FullyEncoded);
    }

    QStringList CNativeBridge::urlsToPaths(const QVariantList& urls) const {
        QStringList out;
        out.reserve(urls.size());
        for (const QVariant& item : urls) {
            const QString u = (item.metaType().id() == QMetaType::QUrl) ? item.toUrl().toString() : item.toString();
            if (u.startsWith(QLatin1StringView("mtp://")) || u.startsWith(QLatin1StringView("adb://"))) {
                out.append(u);
                continue;
            }
            if (!u.startsWith(QLatin1StringView("file://")))
                continue;
            const QString raw     = u.mid(7);
            const QString decoded = QUrl::fromPercentEncoding(raw.toUtf8());
            out.append(decoded.isEmpty() && !raw.isEmpty() ? raw : decoded);
        }
        return out;
    }

} // namespace loaf
