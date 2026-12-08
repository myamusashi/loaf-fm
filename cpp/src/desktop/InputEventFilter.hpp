#pragma once

#include "qelapsedtimer.h"
#include "qmetaobject.h"
#include "qobject.h"
#include "qpointer.h"

#include <vector>

class QQuickItem;
class QVariantAnimation;

namespace loaf {

    // Application-wide event filter for Space Quick Look hold/tap, Ctrl+Wheel zoom, smooth wheel scrolling,
    // and pre-drop mouse button/modifier capture (for external RMB drop menus).
    // Ownership: Qt parent-child (parented to CNativeBridge).
    class CInputEventFilter : public QObject {
        Q_OBJECT

      public:
        explicit CInputEventFilter(QObject* parent = nullptr);

        void                        setScrollStrength(double value);
        void                        setAnimate(bool value);
        void                        cancelScrollAnimation();

        [[nodiscard]] static double scrollMultiplier(double strength);

        [[nodiscard]] int           dropButtons() const {
            return mLastDragButtons;
        }
        [[nodiscard]] int dropModifiers() const {
            return mLastDragModifiers;
        }

      Q_SIGNALS:
        void ctrlScroll(int delta);
        void spacePressed();
        void spaceReleased(qint64 durationMs);

      protected:
        bool eventFilter(QObject* watched, QEvent* event) override;

      private:
        enum class EAxis {
            None,
            X,
            Y,
        };

        void                                 hookItemSignals(QQuickItem* item);

        QVariantAnimation*                   mScrollAnim = nullptr;
        QPointer<QQuickItem>                 mScrollTarget;
        EAxis                                mActiveAxis           = EAxis::None;
        double                               mScrollStrength       = 33.0;
        bool                                 mAnimate              = true;
        double                               mLastWrittenOffset    = 0.0;
        double                               mTargetOffset         = 0.0;
        int                                  mAccumulatedZoomDelta = 0;
        bool                                 mSpaceDown            = false;
        QElapsedTimer                        mSpaceTimer;
        int                                  mLastDragButtons   = 0;
        int                                  mLastDragModifiers = 0;
        std::vector<QMetaObject::Connection> mItemConnections;
    };

} // namespace loaf
