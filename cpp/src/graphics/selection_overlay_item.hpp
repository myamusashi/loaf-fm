#pragma once

#include "qcolor.h"
#include "qquickitem.h"
#include "qrect.h"
#include "qvariant.h"

#include <vector>

namespace loaf {

    // Scene-graph selection highlight overlay (replaces Canvas in FilePane.qml).
    // Ownership: QML-parented QQuickItem; scene-graph node owned by Qt Quick render thread.
    class CSelectionOverlayItem : public QQuickItem {
        Q_OBJECT

        Q_PROPERTY(QVariantList rectangles READ rectangles WRITE setRectangles NOTIFY rectanglesChanged)
        Q_PROPERTY(QColor fillColor READ fillColor WRITE setFillColor NOTIFY fillColorChanged)
        Q_PROPERTY(double cornerRadius READ cornerRadius WRITE setCornerRadius NOTIFY cornerRadiusChanged)

      public:
        explicit CSelectionOverlayItem(QQuickItem* parent = nullptr);

        [[nodiscard]] QVariantList rectangles() const;
        void                       setRectangles(const QVariantList& value);

        [[nodiscard]] QColor       fillColor() const {
            return mFillColor;
        }
        void                 setFillColor(const QColor& value);

        [[nodiscard]] double cornerRadius() const {
            return mCornerRadius;
        }
        void             setCornerRadius(double value);

        Q_INVOKABLE void clearRectangles();
        Q_INVOKABLE void updateGridSelection(QObject* modelObj, int cols, double cellW, double cellH, double contentX, double contentY, double viewportH);
        Q_INVOKABLE void updateGroupedGridSelection(QObject* modelObj, double cellW, double cellH, double contentY, double viewportH);
        Q_INVOKABLE void updateListSelection(QObject* modelObj, double rowH, double spacing, double sectionHeaderH, double listY, double listWidth, double contentY, double originY,
                                             double viewportH, int probedFirst, int probedLast, const QVariantMap& materializedYs);

        [[nodiscard]] const std::vector<QRectF>& computedRectangles() const noexcept {
            return mRects;
        }

      Q_SIGNALS:
        void rectanglesChanged();
        void fillColorChanged();
        void cornerRadiusChanged();

      protected:
        void     geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) override;
        QSGNode* updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData* data) override;

      private:
        void                applyRects(std::vector<QRectF> nextRects);

        std::vector<QRectF> mRects;
        QColor              mFillColor    = QColor(100, 150, 255, 64);
        double              mCornerRadius = 10.0;
    };

} // namespace loaf
