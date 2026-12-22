#pragma once

#include "TerminalController.hpp"
#include "TerminalPainter.hpp"

#include "qcolor.h"
#include "qelapsedtimer.h"
#include "qimage.h"
#include "qpointer.h"
#include "qquickitem.h"
#include "qstring.h"
#include "qtimer.h"

#include <cstdint>
#include <unordered_map>
#include <utility>
#include <vector>

namespace loaf::terminal {

    // Scene-graph terminal viewport item using VSync-coalesced updatePolish() dirty-row painting
    // and QSGSimpleTextureNode GPU upload, plus full Qt key/mouse/wheel/selection/IME forwarding.
    // Ownership: QML-parented QQuickItem; QSGSimpleTextureNode owned by Qt Quick scene graph.
    class CTerminalViewItem : public QQuickItem {
        Q_OBJECT

        Q_PROPERTY(QObject* controller READ controllerObject WRITE setControllerObject NOTIFY controllerChanged)
        Q_PROPERTY(QString fontFamily READ fontFamily WRITE setFontFamily NOTIFY fontChanged)
        Q_PROPERTY(double fontSize READ fontSize WRITE setFontSize NOTIFY fontChanged)
        Q_PROPERTY(QColor selectionColor READ selectionColor WRITE setSelectionColor NOTIFY colorsChanged)
        Q_PROPERTY(QColor searchMatchColor READ searchMatchColor WRITE setSearchMatchColor NOTIFY colorsChanged)
        Q_PROPERTY(QColor searchActiveColor READ searchActiveColor WRITE setSearchActiveColor NOTIFY colorsChanged)
        Q_PROPERTY(bool cursorBlinkEnabled READ cursorBlinkEnabled WRITE setCursorBlinkEnabled NOTIFY cursorBlinkEnabledChanged)
        Q_PROPERTY(bool animate READ animate WRITE setAnimate NOTIFY animateChanged)
        Q_PROPERTY(double bottomCornerRadius READ bottomCornerRadius WRITE setBottomCornerRadius NOTIFY colorsChanged)

      public:
        explicit CTerminalViewItem(QQuickItem* parent = nullptr);

        [[nodiscard]] QObject* controllerObject() const noexcept {
            return mController.data();
        }
        void                  setControllerObject(QObject* obj);

        [[nodiscard]] QString fontFamily() const {
            return mFontFamily;
        }
        void                 setFontFamily(const QString& family);

        [[nodiscard]] double fontSize() const noexcept {
            return mFontSize;
        }
        void                 setFontSize(double pt);

        [[nodiscard]] QColor selectionColor() const {
            return mSelectionColor;
        }
        void                 setSelectionColor(const QColor& c);

        [[nodiscard]] QColor searchMatchColor() const {
            return mSearchMatchColor;
        }
        void                 setSearchMatchColor(const QColor& c);

        [[nodiscard]] QColor searchActiveColor() const {
            return mSearchActiveColor;
        }
        void               setSearchActiveColor(const QColor& c);

        [[nodiscard]] bool cursorBlinkEnabled() const noexcept {
            return mCursorBlinkEnabled;
        }
        void               setCursorBlinkEnabled(bool enabled);

        [[nodiscard]] bool animate() const noexcept {
            return mAnimate;
        }
        void                 setAnimate(bool enabled);

        [[nodiscard]] double bottomCornerRadius() const noexcept {
            return mBottomCornerRadius;
        }
        void             setBottomCornerRadius(double radius);

        Q_INVOKABLE void requestFullRedraw();

      Q_SIGNALS:
        void controllerChanged();
        void fontChanged();
        void colorsChanged();
        void cursorBlinkEnabledChanged();
        void animateChanged();
        void searchRequested();
        void zoomDeltaRequested(int delta);
        void zoomResetRequested();
        void contextMenuRequested(double x, double y, const QString& hyperlink);

      protected:
        void     geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) override;
        void     updatePolish() override;
        QSGNode* updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData* data) override;

        void     keyPressEvent(QKeyEvent* event) override;
        void     keyReleaseEvent(QKeyEvent* event) override;
        void     mousePressEvent(QMouseEvent* event) override;
        void     mouseMoveEvent(QMouseEvent* event) override;
        void     mouseReleaseEvent(QMouseEvent* event) override;
        void     hoverMoveEvent(QHoverEvent* event) override;
        void     hoverLeaveEvent(QHoverEvent* event) override;
        void     wheelEvent(QWheelEvent* event) override;
        void     focusInEvent(QFocusEvent* event) override;
        void     focusOutEvent(QFocusEvent* event) override;
        void     inputMethodEvent(QInputMethodEvent* event) override;
        QVariant inputMethodQuery(Qt::InputMethodQuery query) const override;

      private:
        void                                                      rebuildFontMetrics();
        void                                                      syncTerminalGridSize();
        void                                                      updateBlinkTimer();
        void                                                      updateHoveredHyperlink(const QPointF& pos, Qt::KeyboardModifiers mods);
        [[nodiscard]] std::pair<uint16_t, uint16_t>               pixelToCell(const QPointF& pos) const noexcept;
        [[nodiscard]] QImage                                      resolveCachedImage(uint32_t imageId, uint64_t generation);

        QPointer<CTerminalController>                             mController;
        QString                                                   mFontFamily;
        double                                                    mFontSize           = 11.0;
        QColor                                                    mSelectionColor     = QColor(130, 170, 255, 76);
        QColor                                                    mSearchMatchColor   = QColor(250, 190, 60, 72);
        QColor                                                    mSearchActiveColor  = QColor(250, 160, 30, 140);
        bool                                                      mCursorBlinkEnabled = true;
        bool                                                      mAnimate            = true;
        double                                                    mBottomCornerRadius = 0.0;

        SPaintMetrics                                             mMetrics;
        QImage                                                    mBackingImage;
        uint64_t                                                  mBackingGeneration  = 0;
        uint64_t                                                  mUploadedGeneration = 0;
        bool                                                      mForceFullRepaint   = true;
        bool                                                      mCursorBlinkOn      = true;
        bool                                                      mSelecting          = false;
        int                                                       mHoveredLinkRow     = -1;
        int                                                       mHoveredLinkCol     = -1;
        double                                                    mWheelRemainder     = 0.0;
        QString                                                   mPreeditText;
        SCursorState                                              mLastCursor{};
        std::vector<SRenderRow>                                   mCachedRows;
        std::vector<SImagePlacement>                              mPlacements;
        std::unordered_map<uint32_t, std::pair<uint64_t, QImage>> mImageCache;

        QTimer                                                    mCursorBlinkTimer;
        QElapsedTimer                                             mClickClock;
    };

} // namespace loaf::terminal
