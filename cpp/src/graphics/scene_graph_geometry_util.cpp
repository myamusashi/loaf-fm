#include "scene_graph_geometry_util.hpp"

#include "qsgflatcolormaterial.h"
#include "qsgnode.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <span>

namespace loaf {

    namespace {

        struct SUnitArcPoint {
            float cosValue = 0.0F;
            float sinValue = 0.0F;
        };

        consteval double constevalCos(double x) {
            double term = 1.0;
            double sum  = 1.0;
            for (int k = 1; k <= 9; ++k) {
                term *= -(x * x) / static_cast<double>((2 * k - 1) * (2 * k));
                sum += term;
            }
            return sum;
        }

        consteval double constevalSin(double x) {
            double term = x;
            double sum  = x;
            for (int k = 1; k <= 9; ++k) {
                term *= -(x * x) / static_cast<double>((2 * k) * (2 * k + 1));
                sum += term;
            }
            return sum;
        }

        template <std::size_t Steps>
        consteval std::array<SUnitArcPoint, Steps + 1U> makeQuarterArcLut() {
            std::array<SUnitArcPoint, Steps + 1U> lut{};
            constexpr double                      kHalfPi = std::numbers::pi * 0.5;
            for (std::size_t i = 0; i <= Steps; ++i) {
                const double angle = kHalfPi * static_cast<double>(i) / static_cast<double>(Steps);
                lut[i]             = {.cosValue = static_cast<float>(constevalCos(angle)), .sinValue = static_cast<float>(constevalSin(angle))};
            }
            return lut;
        }

        constexpr auto kQuarterArcLut4 = makeQuarterArcLut<4>();
        constexpr auto kQuarterArcLut5 = makeQuarterArcLut<5>();

        void           appendRingFromQuarterArc(std::vector<QSGGeometry::Point2D>& vertices, float x, float y, float width, float height, float clampedRadius,
                                                std::span<const SUnitArcPoint> arc) {
            const std::size_t ringSize = arc.size() * 4U;
            const float       rightX   = x + width - clampedRadius;
            const float       leftX    = x + clampedRadius;
            const float       topY     = y + clampedRadius;
            const float       bottomY  = y + height - clampedRadius;

            auto              emitFan = [&](std::span<const QSGGeometry::Point2D> ring) {
                QSGGeometry::Point2D center{};
                center.set(x + width * 0.5F, y + height * 0.5F);
                vertices.reserve(vertices.size() + ring.size() * 3U);
                for (std::size_t i = 0; i < ring.size(); ++i) {
                    vertices.push_back(center);
                    vertices.push_back(ring[i]);
                    vertices.push_back(ring[(i + 1U) % ring.size()]);
                }
            };

            auto fillRing = [&](std::span<QSGGeometry::Point2D> ring) {
                const std::size_t n = arc.size();
                for (std::size_t i = 0; i < n; ++i) {
                    const float c = arc[i].cosValue * clampedRadius;
                    const float s = arc[i].sinValue * clampedRadius;
                    // Corner 0 (top-right, -pi/2..0): (sin, -cos)
                    ring[i].set(rightX + s, topY - c);
                    // Corner 1 (bottom-right, 0..pi/2): (cos, sin)
                    ring[n + i].set(rightX + c, bottomY + s);
                    // Corner 2 (bottom-left, pi/2..pi): (-sin, cos)
                    ring[2U * n + i].set(leftX - s, bottomY + c);
                    // Corner 3 (top-left, pi..3pi/2): (-cos, -sin)
                    ring[3U * n + i].set(leftX - c, topY - s);
                }
            };

            if (ringSize <= 32U) {
                std::array<QSGGeometry::Point2D, 32>  stackRing{};
                const std::span<QSGGeometry::Point2D> ring(stackRing.data(), ringSize);
                fillRing(ring);
                emitFan(ring);
            } else {
                std::vector<QSGGeometry::Point2D> heapRing(ringSize);
                fillRing(heapRing);
                emitFan(heapRing);
            }
        }

    } // namespace

    void appendRoundedRect(std::vector<QSGGeometry::Point2D>& vertices, float x, float y, float width, float height, float radius, int steps) {
        if (width <= 0.0F || height <= 0.0F || steps <= 0)
            return;
        const float clampedRadius = std::min(radius, std::min(width, height) * 0.5F);

        if (steps == 4) {
            appendRingFromQuarterArc(vertices, x, y, width, height, clampedRadius, kQuarterArcLut4);
            return;
        }
        if (steps == 5) {
            appendRingFromQuarterArc(vertices, x, y, width, height, clampedRadius, kQuarterArcLut5);
            return;
        }

        const std::size_t          count   = static_cast<std::size_t>(steps) + 1U;
        constexpr float            kHalfPi = std::numbers::pi_v<float> * 0.5F;
        std::vector<SUnitArcPoint> dynamicArc(count);
        for (std::size_t i = 0; i < count; ++i) {
            const float angle = kHalfPi * static_cast<float>(i) / static_cast<float>(steps);
            dynamicArc[i]     = {.cosValue = std::cos(angle), .sinValue = std::sin(angle)};
        }
        appendRingFromQuarterArc(vertices, x, y, width, height, clampedRadius, dynamicArc);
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
        if (!vertices.empty())
            std::ranges::copy(vertices, geometry->vertexDataAsPoint2D());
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
