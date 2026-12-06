#include "scene_graph_geometry_util.hpp"

#include "qsgflatcolormaterial.h"
#include "qsgnode.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace loaf {

    void appendRoundedRect(std::vector<QSGGeometry::Point2D>& vertices, float x, float y, float width, float height, float radius, int steps) {
        if (width <= 0.0F || height <= 0.0F)
            return;
        const float                       clampedRadius = std::min(radius, std::min(width, height) * 0.5F);
        const float                       centerX       = x + width * 0.5F;
        const float                       centerY       = y + height * 0.5F;

        std::vector<QSGGeometry::Point2D> ring;
        ring.reserve(static_cast<std::size_t>(steps + 1) * 4U);

        const auto addArc = [&](float arcCenterX, float arcCenterY, float startAngle, float endAngle) {
            for (int i = 0; i <= steps; ++i) {
                const float          t     = static_cast<float>(i) / static_cast<float>(steps);
                const float          angle = startAngle + (endAngle - startAngle) * t;
                QSGGeometry::Point2D point{};
                point.set(arcCenterX + std::cos(angle) * clampedRadius, arcCenterY + std::sin(angle) * clampedRadius);
                ring.push_back(point);
            }
        };

        constexpr float kPi = std::numbers::pi_v<float>;
        addArc(x + width - clampedRadius, y + clampedRadius, -kPi * 0.5F, 0.0F);
        addArc(x + width - clampedRadius, y + height - clampedRadius, 0.0F, kPi * 0.5F);
        addArc(x + clampedRadius, y + height - clampedRadius, kPi * 0.5F, kPi);
        addArc(x + clampedRadius, y + clampedRadius, kPi, kPi * 1.5F);

        QSGGeometry::Point2D center{};
        center.set(centerX, centerY);
        for (std::size_t i = 0; i < ring.size(); ++i) {
            vertices.push_back(center);
            vertices.push_back(ring[i]);
            vertices.push_back(ring[(i + 1U) % ring.size()]);
        }
    }

    void updateFlatColorGeometryNode(QSGGeometryNode* node, const std::vector<QSGGeometry::Point2D>& vertices, const QColor& color) {
        QSGGeometry* geometry = node->geometry();
        if (geometry == nullptr) {
            geometry = new QSGGeometry(QSGGeometry::defaultAttributes_Point2D(), static_cast<int>(vertices.size()));
            geometry->setDrawingMode(QSGGeometry::DrawTriangles);
            node->setGeometry(geometry);
            node->setFlag(QSGNode::OwnsGeometry);
        } else {
            geometry->allocate(static_cast<int>(vertices.size()));
        }
        if (!vertices.empty()) {
            auto* dst = geometry->vertexDataAsPoint2D();
            for (std::size_t i = 0; i < vertices.size(); ++i)
                dst[i] = vertices[i];
        }
        node->markDirty(QSGNode::DirtyGeometry);

        auto* material = static_cast<QSGFlatColorMaterial*>(node->material());
        if (material == nullptr) {
            material = new QSGFlatColorMaterial();
            material->setColor(color);
            node->setMaterial(material);
            node->setFlag(QSGNode::OwnsMaterial);
        } else if (material->color() != color) {
            material->setColor(color);
            node->markDirty(QSGNode::DirtyMaterial);
        }
    }

} // namespace loaf
