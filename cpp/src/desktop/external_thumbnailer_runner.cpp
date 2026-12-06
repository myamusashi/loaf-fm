#include "external_thumbnailer_runner.hpp"

#include "qdir.h"
#include "qfile.h"
#include "qfileinfo.h"
#include "qlist.h"
#include "qset.h"
#include "qstandardpaths.h"

namespace loaf {
    namespace {

        struct SThumbnailer {
            QString     exec;
            QStringList mimes;
        };

        QList<SThumbnailer> loadThumbnailers() {
            QList<SThumbnailer> out;
            const QStringList   dirs = QStandardPaths::locateAll(QStandardPaths::GenericDataLocation, QStringLiteral("thumbnailers"), QStandardPaths::LocateDirectory);
            QSet<QString>       seen;
            for (const QString& dir : dirs) {
                const QFileInfoList files = QDir(dir).entryInfoList({QStringLiteral("*.thumbnailer")}, QDir::Files);
                for (const QFileInfo& info : files) {
                    if (seen.contains(info.fileName()))
                        continue;
                    seen.insert(info.fileName());
                    QFile file(info.absoluteFilePath());
                    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
                        continue;
                    SThumbnailer thumbnailer;
                    QString      tryExec;
                    bool         inGroup = false;
                    while (!file.atEnd()) {
                        const QString line = QString::fromUtf8(file.readLine()).trimmed();
                        if (line.startsWith(QLatin1Char('['))) {
                            inGroup = line == QLatin1StringView("[Thumbnailer Entry]");
                            continue;
                        }
                        if (!inGroup)
                            continue;
                        const qsizetype eq = line.indexOf(QLatin1Char('='));
                        if (eq < 0)
                            continue;
                        const QString key   = line.left(eq).trimmed();
                        const QString value = line.mid(eq + 1).trimmed();
                        if (key == QLatin1StringView("Exec"))
                            thumbnailer.exec = value;
                        else if (key == QLatin1StringView("TryExec"))
                            tryExec = value;
                        else if (key == QLatin1StringView("MimeType"))
                            thumbnailer.mimes = value.split(QLatin1Char(';'), Qt::SkipEmptyParts);
                    }
                    if (!tryExec.isEmpty() && QStandardPaths::findExecutable(tryExec).isEmpty() && !QFileInfo(tryExec).isExecutable())
                        continue;
                    if (!thumbnailer.exec.isEmpty() && !thumbnailer.mimes.isEmpty())
                        out.append(thumbnailer);
                }
            }
            return out;
        }

        const QList<SThumbnailer>& thumbnailers() {
            static const QList<SThumbnailer> list = loadThumbnailers();
            return list;
        }

        const SThumbnailer* thumbnailerFor(const QMimeType& mime) {
            for (const SThumbnailer& t : thumbnailers()) {
                for (const QString& m : t.mimes) {
                    if (mime.inherits(m))
                        return &t;
                }
            }
            return nullptr;
        }

    } // namespace

    QStringList CExternalThumbnailerRunner::expandExec(const QString& exec, const QString& input, const QString& uri, const QString& output, int size) {
        QStringList args;
        QString     current;
        bool        inQuote  = false;
        bool        hasToken = false;
        for (qsizetype i = 0; i < exec.size(); ++i) {
            const QChar c = exec.at(i);
            if (c == QLatin1Char('"')) {
                inQuote  = !inQuote;
                hasToken = true;
            } else if (c.isSpace() && !inQuote) {
                if (hasToken || !current.isEmpty())
                    args << current;
                current.clear();
                hasToken = false;
            } else if (c == QLatin1Char('%') && i + 1 < exec.size()) {
                const QChar code = exec.at(++i);
                switch (code.toLatin1()) {
                    case 'i': current += input; break;
                    case 'u': current += uri; break;
                    case 'o': current += output; break;
                    case 's': current += QString::number(size); break;
                    case '%': current += QLatin1Char('%'); break;
                    default: break;
                }
                hasToken = true;
            } else {
                current += c;
            }
        }
        if (hasToken || !current.isEmpty())
            args << current;
        return args;
    }

    SExternalThumbnailPrepareResult CExternalThumbnailerRunner::prepareTask(const QMimeType& mime, const QString& filePath, const QByteArray& uri, int size) {
        const SThumbnailer* thumbnailer = thumbnailerFor(mime);
        if (!thumbnailer)
            return {EExternalThumbnailPrepareStatus::NotSupported, std::nullopt};
        auto tempDir = std::make_shared<QTemporaryDir>();
        if (!tempDir->isValid())
            return {EExternalThumbnailPrepareStatus::TransientError, std::nullopt};
        const QString outPath = tempDir->filePath(QStringLiteral("thumb.png"));
        QStringList   args    = expandExec(thumbnailer->exec, filePath, QString::fromLatin1(uri), outPath, size);
        if (args.isEmpty())
            return {EExternalThumbnailPrepareStatus::NotSupported, std::nullopt};

        SExternalThumbnailTask task;
        task.program = args.takeFirst();
        task.args    = std::move(args);
        task.tempDir = std::move(tempDir);
        task.outPath = outPath;
        return {EExternalThumbnailPrepareStatus::Ready, std::move(task)};
    }

    SAsyncProcessSpec CExternalThumbnailerRunner::buildProcessSpec(const SExternalThumbnailTask& task, std::shared_ptr<std::atomic<bool>> cancelFlag,
                                                                   std::shared_ptr<std::atomic<bool>> shutdownFlag) {
        SAsyncProcessSpec spec;
        spec.program       = task.program;
        spec.args          = task.args;
        spec.timeoutMs     = 15000;
        spec.discardOutput = true;
        spec.cancelFlag    = std::move(cancelFlag);
        spec.cancelCheck   = [shutdown = std::move(shutdownFlag)]() { return shutdown->load(std::memory_order_relaxed); };
        return spec;
    }

} // namespace loaf
