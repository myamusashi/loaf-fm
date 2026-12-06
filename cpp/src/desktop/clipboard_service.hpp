#pragma once

#include "qobject.h"
#include "qstring.h"
#include "qstringlist.h"
#include "qvariant.h"

namespace loaf {

    // Multi-protocol system clipboard manager (x-loaf-files, gnome-copied-files, text/uri-list + x-kde-cutselection).
    // Ownership: Qt parent-child (parented to CNativeBridge).
    class CClipboardService : public QObject {
        Q_OBJECT

      public:
        explicit CClipboardService(QObject* parent = nullptr);

        void                      setFiles(const QStringList& paths, bool cut);
        [[nodiscard]] QVariantMap files();
        [[nodiscard]] bool        hasFiles();
        void                      setText(const QString& text);
        void                      clearIfOurs();

      Q_SIGNALS:
        void changed();

      private:
        void        refreshCache();

        QVariantMap mCache;
        bool        mCached = false;
    };

} // namespace loaf
