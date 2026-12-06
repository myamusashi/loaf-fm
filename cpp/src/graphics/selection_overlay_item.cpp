#include "selection_overlay_item.hpp"

#include "scene_graph_geometry_util.hpp"

#include "qrect.h"
#include "qsggeometry.h"
#include "qsgnode.h"

#include <vector>

namespace loaf {

    namespace {

        constexpr int kCornerArcSteps = 5;

    } // namespace

    CSelectionOverlayItem::CSelectionOverlayItem(QQuickItem* parent) : QQuickItem(parent) {
        setFlag(ItemHasContents, true);
    }

    void CSelectionOverlayItem::setRectangles(const QVariantList& value) {
        if (mRectangles == value)
            return;
        mRectangles = value;
        Q_EMIT rectanglesChanged();
        update();
    }

    void CSelectionOverlayItem::setFillColor(const QColor& value) {
        if (mFillColor == value)
            return;
        mFillColor = value;
        Q_EMIT fillColorChanged();
        update();
    }

    void CSelectionOverlayItem::setCornerRadius(double value) {
        if (qFuzzyCompare(mCornerRadius, value))
            return;
        mCornerRadius = value;
        Q_EMIT cornerRadiusChanged();
        update();
    }

    void CSelectionOverlayItem::geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) {
        QQuickItem::geometryChange(newGeometry, oldGeometry);
        if (newGeometry.size() != oldGeometry.size())
            update();
    }

    QSGNode* CSelectionOverlayItem::updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData* data) {
        Q_UNUSED(data);
        auto* node = static_cast<QSGGeometryNode*>(oldNode);
        if (node == nullptr)
            node = new QSGGeometryNode();

        constexpr std::size_t             kVertsPerRect = static_cast<std::size_t>(kCornerArcSteps + 1) * 4U * 3U;
        std::vector<QSGGeometry::Point2D> verts;
        verts.reserve(static_cast<std::size_t>(mRectangles.size()) * kVertsPerRect);
        const float radius = static_cast<float>(mCornerRadius);
        for (const QVariant& v : mRectangles) {
            if (v.canConvert<QRectF>()) {
                const QRectF r = v.toRectF();
                appendRoundedRect(verts, static_cast<float>(r.x()), static_cast<float>(r.y()), static_cast<float>(r.width()), static_cast<float>(r.height()), radius,
                                  kCornerArcSteps);
            } else if (v.typeId() == QMetaType::QVariantMap) {
                const QVariantMap m = v.toMap();
                appendRoundedRect(verts, static_cast<float>(m.value(QStringLiteral("x")).toDouble()), static_cast<float>(m.value(QStringLiteral("y")).toDouble()),
                                  static_cast<float>(m.value(QStringLiteral("width")).toDouble()), static_cast<float>(m.value(QStringLiteral("height")).toDouble()), radius,
                                  kCornerArcSteps);
            }
        }

        updateFlatColorGeometryNode(node, verts, mFillColor);
        return node;
    }

} // namespace loaf
