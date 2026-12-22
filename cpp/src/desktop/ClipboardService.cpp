#include "ClipboardService.hpp"

#include "portal/Filter.hpp"

#include "qbytearray.h"
#include "qclipboard.h"
#include "qguiapplication.h"
#include "qmimedata.h"
#include "qurl.h"

namespace loaf {

    CClipboardService::CClipboardService(QObject* parent) : QObject(parent) {
        if (auto* clipboard = QGuiApplication::clipboard()) {
            connect(clipboard, &QClipboard::dataChanged, this, [this]() {
                mCached = false;
                Q_EMIT changed();
            });
        }
    }

    void CClipboardService::setFiles(const QStringList& paths, bool cut) {
        auto* clipboard = QGuiApplication::clipboard();
        if (!clipboard)
            return;

        auto*       mime = new QMimeData();
        QList<QUrl> urls;
        QByteArray  gnomePayload = cut ? QByteArray("cut\n") : QByteArray("copy\n");
        QByteArray  loafPayload  = cut ? QByteArray("cut\n") : QByteArray("copy\n");
        QStringList plainLines;

        for (const QString& p : paths) {
            plainLines.append(p);
            if (!p.startsWith(QLatin1StringView("mtp://")) && !p.startsWith(QLatin1StringView("adb://"))) {
                const QUrl       u   = QUrl::fromLocalFile(p);
                const QByteArray enc = u.toEncoded();
                urls.append(u);
                gnomePayload.append(enc).append('\n');
                loafPayload.append(enc).append('\n');
            } else {
                loafPayload.append(p.toUtf8()).append('\n');
            }
        }

        mime->setData(QStringLiteral("application/x-loaf-files"), loafPayload);
        if (!urls.isEmpty()) {
            mime->setUrls(urls);
            mime->setData(QStringLiteral("x-special/gnome-copied-files"), gnomePayload);
            mime->setData(QStringLiteral("application/x-kde-cutselection"), cut ? QByteArray("1") : QByteArray("0"));
        }
        mime->setText(plainLines.join(QLatin1Char('\n')));
        clipboard->setMimeData(mime);
        mCached = false;
    }

    void CClipboardService::refreshCache() {
        mCache.clear();
        mCache.insert(QStringLiteral("paths"), QStringList{});
        mCache.insert(QStringLiteral("cut"), false);
        mCached = true;

        const auto* clipboard = QGuiApplication::clipboard();
        if (!clipboard)
            return;
        const QMimeData* mime = clipboard->mimeData();
        if (!mime)
            return;

        if (mime->hasFormat(QStringLiteral("application/x-loaf-files"))) {
            const QStringList lines = QString::fromUtf8(mime->data(QStringLiteral("application/x-loaf-files"))).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
            if (!lines.isEmpty()) {
                const bool  cut = lines.first() == QLatin1StringView("cut");
                QStringList paths;
                for (qsizetype i = 1; i < lines.size(); ++i) {
                    const QString& line = lines.at(i);
                    if (line.startsWith(QLatin1StringView("file://"))) {
                        if (const auto decoded = portal::fileUriToPath(line.toStdString()))
                            paths.append(QString::fromStdString(decoded->string()));
                    } else {
                        paths.append(line);
                    }
                }
                mCache.insert(QStringLiteral("paths"), paths);
                mCache.insert(QStringLiteral("cut"), cut);
                return;
            }
        }

        if (mime->hasFormat(QStringLiteral("x-special/gnome-copied-files"))) {
            const QStringList lines = QString::fromUtf8(mime->data(QStringLiteral("x-special/gnome-copied-files"))).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
            if (!lines.isEmpty()) {
                const bool  cut = lines.first() == QLatin1StringView("cut");
                QStringList paths;
                for (qsizetype i = 1; i < lines.size(); ++i) {
                    const QUrl u(lines.at(i));
                    if (u.isLocalFile())
                        paths.append(u.toLocalFile());
                }
                mCache.insert(QStringLiteral("paths"), paths);
                mCache.insert(QStringLiteral("cut"), cut);
                return;
            }
        }

        if (mime->hasUrls()) {
            QStringList paths;
            for (const QUrl& u : mime->urls()) {
                if (u.isLocalFile())
                    paths.append(u.toLocalFile());
            }
            const bool cut = mime->data(QStringLiteral("application/x-kde-cutselection")) == QByteArray("1");
            mCache.insert(QStringLiteral("paths"), paths);
            mCache.insert(QStringLiteral("cut"), cut);
        }
    }

    QVariantMap CClipboardService::files() {
        if (!mCached)
            refreshCache();
        return mCache;
    }

    bool CClipboardService::hasFiles() {
        if (!mCached)
            refreshCache();
        return !mCache.value(QStringLiteral("paths")).toStringList().isEmpty();
    }

    void CClipboardService::setText(const QString& text) {
        if (auto* clipboard = QGuiApplication::clipboard())
            clipboard->setText(text);
    }

    void CClipboardService::clearIfOurs() {
        auto* clipboard = QGuiApplication::clipboard();
        if (!clipboard)
            return;
        const QMimeData* mime = clipboard->mimeData();
        if (mime && mime->hasFormat(QStringLiteral("application/x-loaf-files")))
            clipboard->clear();
    }

} // namespace loaf
