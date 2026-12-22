#pragma once

#include "../utils/GuiDispatcher.hpp"
#include "UndoStack.hpp"

#include "qobject.h"
#include "qstring.h"
#include "qvariant.h"

namespace loaf {

    class COperationTracker;

    // Ownership: QObject child of CLoafCore (or stack/parented in tests); mOperationTracker is non-owning.
    class CFileOperationsController : public QObject {
        Q_OBJECT

      public:
        explicit CFileOperationsController(COperationTracker* operationTracker, QObject* parent = nullptr);
        ~CFileOperationsController() override;

        [[nodiscard]] bool        canUndo() const;
        [[nodiscard]] bool        canRedo() const;
        [[nodiscard]] bool        trashEmpty() const;

        void                      refreshTrashEmpty();
        void                      transfer(const QString& pathsJson, const QString& destDir, const QString& mode, const QString& resolution);
        [[nodiscard]] QString     checkConflicts(const QString& pathsJson, const QString& destDir) const;
        void                      trashItems(const QString& pathsJson);
        void                      deleteItems(const QString& pathsJson);
        void                      restoreItems(const QString& pathsJson);
        void                      emptyTrash();
        [[nodiscard]] QString     createFolder(const QString& parentDir, const QString& name);
        [[nodiscard]] QString     createFile(const QString& parentDir, const QString& name);
        [[nodiscard]] QString     createFromTemplate(const QString& templatePath, const QString& destDir);
        void                      startCreateFromTemplate(const QString& templatePath, const QString& destDir);
        [[nodiscard]] QString     createSymlink(const QString& target, const QString& linkPath);
        [[nodiscard]] QString     renameItem(const QString& path, const QString& newName);
        [[nodiscard]] QString     batchRename(const QString& pairsJson);
        void                      undo();
        void                      redo();
        void                      compress(const QString& pathsJson, const QString& format, const QString& password);
        void                      extract(const QString& archivePath, bool intoSubfolder, const QString& password);
        [[nodiscard]] bool        isArchiveFile(const QString& path) const;
        void                      setStarred(const QString& pathsJson, bool on);
        [[nodiscard]] QString     setPermissions(const QString& path, int mode, bool recursive);
        void                      startSetPermissions(const QString& path, int mode, bool recursive);
        [[nodiscard]] QVariantMap probePath(const QString& path) const;
        [[nodiscard]] QString     itemInfo(const QString& path) const;
        [[nodiscard]] QString     quickLook(const QString& path) const;
        void                      startQuickLook(const QString& path);
        void                      startQuickLookLink(const QString& sourcePath, const QString& target);
        void                      startDirSize(const QString& key, const QString& pathsJson);
        void                      startItemDetails(const QString& path);

      signals:
        void canUndoChanged();
        void canRedoChanged();
        void trashEmptyChanged();
        void notify(const QString& kind, const QString& text);
        void operationFinished(const QString& kind, bool ok, const QString& resultJson);
        void passwordRequired(const QString& json);
        void starredChanged();
        void dirSizeReady(const QString& key, const QString& json);
        void itemDetailsReady(const QString& path, const QString& json);
        void quickLookReady(const QString& path, const QString& json);
        void quickLookLinkResolved(const QString& sourcePath, const QString& resolvedPath);
        void permissionsChanged(const QString& path, const QString& error);
        void templateCreated(const QString& destDir, const QString& createdPath, const QString& error);

      private:
        void               refreshUndoSignals();

        COperationTracker* mOperationTracker = nullptr;
        CUndoStack         mUndoStack;
        bool               mUndoBusy   = false;
        bool               mTrashEmpty = true;
        CGuiDispatcher     mDispatcher;
    };

} // namespace loaf
