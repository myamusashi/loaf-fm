#pragma once

#include "qelapsedtimer.h"
#include "qobject.h"
#include "qpointer.h"

class QQuickItem;
class QTimer;

namespace loaf {

    // Application-wide event filter for Space Quick Look hold/tap, Ctrl+Wheel zoom, smooth wheel scrolling,
    // and pre-drop mouse button/modifier capture (for external RMB drop menus).
    // Ownership: Qt parent-child (parented to CNativeBridge).
    class CInputEventFilter : public QObject {
        Q_OBJECT

      public:
        explicit CInputEventFilter(QObject* parent = nullptr);

        void              setScrollStrength(double value);
        void              setAnimate(bool value);
        void              cancelScrollAnimation();

        [[nodiscard]] int dropButtons() const {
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
        void                 stepSmoothScroll();

        QTimer*              mScrollTimer = nullptr;
        QPointer<QQuickItem> mScrollTarget;
        double               mScrollStrength = 1.0;
        bool                 mAnimate        = true;
        double               mTargetY        = 0.0;
        bool                 mSpaceDown      = false;
        QElapsedTimer        mSpaceTimer;
        int                  mLastDragButtons   = 0;
        int                  mLastDragModifiers = 0;
    };

} // namespace loaf
