#pragma once

#include "../core/async_process.hpp"

#include "qbytearray.h"
#include "qmimetype.h"
#include "qstring.h"
#include "qstringlist.h"
#include "qtemporarydir.h"
#include "qtypes.h"

#include <atomic>
#include <memory>
#include <optional>

namespace loaf {

    struct SExternalThumbnailTask {
        QString                        program;
        QStringList                    args;
        std::shared_ptr<QTemporaryDir> tempDir;
        QString                        outPath;
        QString                        cached;
        QString                        failMarker;
        QByteArray                     uri;
        QString                        mtime;
        qint64                         mtimeSecs  = 0;
        int                            flavorSize = 128;
    };

    enum class EExternalThumbnailPrepareStatus {
        Ready,
        NotSupported,
        TransientError,
    };

    struct SExternalThumbnailPrepareResult {
        EExternalThumbnailPrepareStatus       status = EExternalThumbnailPrepareStatus::NotSupported;
        std::optional<SExternalThumbnailTask> task;
    };

    class CExternalThumbnailerRunner {
      public:
        [[nodiscard]] static QStringList                     expandExec(const QString& exec, const QString& input, const QString& uri, const QString& output, int size);
        [[nodiscard]] static SExternalThumbnailPrepareResult prepareTask(const QMimeType& mime, const QString& filePath, const QByteArray& uri, int size);
        [[nodiscard]] static SAsyncProcessSpec               buildProcessSpec(const SExternalThumbnailTask& task, std::shared_ptr<std::atomic<bool>> cancelFlag,
                                                                              std::shared_ptr<std::atomic<bool>> shutdownFlag);
    };

} // namespace loaf
