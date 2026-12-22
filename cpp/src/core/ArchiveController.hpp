#pragma once

#include "../utils/GuiDispatcher.hpp"

#include "qobject.h"
#include "qstring.h"

namespace loaf {

    class COperationTracker;

    // Coordinates async archive compression, extraction, and archive-type detection.
    // Ownership: QObject child of CLoafCore; mOperationTracker is non-owning.
    class CArchiveController : public QObject {
        Q_OBJECT

      public:
        explicit CArchiveController(COperationTracker* operationTracker, QObject* parent = nullptr);
        ~CArchiveController() override;

        void               compress(const QString& pathsJson, const QString& format, const QString& password);
        void               extract(const QString& archivePath, bool intoSubfolder, const QString& password);
        [[nodiscard]] bool isArchiveFile(const QString& path) const;

      signals:
        void notify(const QString& kind, const QString& text);
        void operationFinished(const QString& kind, bool ok, const QString& resultJson);
        void passwordRequired(const QString& json);

      private:
        COperationTracker* mOperationTracker = nullptr;
        CGuiDispatcher     mDispatcher;
    };

} // namespace loaf
