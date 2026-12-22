#pragma once

#include "../utils/GuiDispatcher.hpp"

#include "qobject.h"
#include "qstring.h"
#include "qvariant.h"

namespace loaf {

    // Read-only path/item inspection, QuickLook, directory size, and metadata detail queries.
    // Ownership: QObject child of CLoafCore.
    class CFileInspectionController : public QObject {
        Q_OBJECT

      public:
        explicit CFileInspectionController(QObject* parent = nullptr);
        ~CFileInspectionController() override;

        [[nodiscard]] QVariantMap probePath(const QString& path) const;
        [[nodiscard]] QString     itemInfo(const QString& path) const;
        [[nodiscard]] QString     guessQuickLookKind(const QString& path) const;
        [[nodiscard]] QString     quickLook(const QString& path) const;
        void                      startQuickLook(const QString& path);
        void                      startQuickLookLink(const QString& sourcePath, const QString& target);
        void                      startDirSize(const QString& key, const QString& pathsJson);
        void                      startItemDetails(const QString& path);

      signals:
        void dirSizeReady(const QString& key, const QString& json);
        void itemDetailsReady(const QString& path, const QString& json);
        void quickLookReady(const QString& path, const QString& json);
        void quickLookLinkResolved(const QString& sourcePath, const QString& resolvedPath);

      private:
        CGuiDispatcher mDispatcher;
    };

} // namespace loaf
