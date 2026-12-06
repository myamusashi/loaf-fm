#pragma once

#include "../network/network_service.hpp"
#include "gui_dispatcher.hpp"

#include "qobject.h"
#include "qstring.h"

#include <functional>
#include <vector>

namespace loaf {

    struct SPlacesContext {
        QString                      pcName;
        QString                      hostname;
        QString                      deviceType;
        std::vector<SNetworkProfile> profiles;
    };

    // Ownership: QObject child of CLoafCore (or stack/parented in tests).
    class CPlacesController : public QObject {
        Q_OBJECT

      public:
        explicit CPlacesController(std::function<SPlacesContext()> contextProvider, QObject* parent = nullptr);
        ~CPlacesController() override;

        [[nodiscard]] QString placesJson() const;
        [[nodiscard]] QString frequentDirsJson() const;

        void                  loadPlaces();
        [[nodiscard]] QString allPlacesJson() const;
        void                  addBookmark(const QString& path);
        void                  removeBookmark(const QString& path);
        [[nodiscard]] bool    isBookmarked(const QString& path) const;
        void                  editPlace(const QString& id, const QString& name, const QString& path);
        void                  movePlace(const QString& id, int targetIdx);
        void                  setPlaceHidden(const QString& id, bool hidden);
        void                  resetPlaces();
        [[nodiscard]] QString userDir(const QString& key) const;
        void                  refreshFrequentDirs();

      signals:
        void placesJsonChanged();
        void frequentDirsJsonChanged();
        void notify(const QString& kind, const QString& text);

      private:
        std::function<SPlacesContext()> mContextProvider;
        QString                         mPlacesJson       = QStringLiteral("[]");
        QString                         mFrequentDirsJson = QStringLiteral("[]");
        CGuiDispatcher                  mDispatcher;
    };

} // namespace loaf
