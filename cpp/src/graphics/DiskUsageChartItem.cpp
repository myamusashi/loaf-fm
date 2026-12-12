#include "DiskUsageChartItem.hpp"

#include "qsggeometry.h"
#include "qsgnode.h"
#include "qsgvertexcolormaterial.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <numbers>

namespace loaf {

    namespace {

        constexpr double kPi    = std::numbers::pi;
        constexpr double kTwoPi = 2.0 * std::numbers::pi;

        struct SRgba8 {
            unsigned char r = 0;
            unsigned char g = 0;
            unsigned char b = 0;
            unsigned char a = 0;
        };

        [[nodiscard]] SRgba8 premultiply(const QColor& c) {
            const float a = std::clamp(static_cast<float>(c.alphaF()), 0.0F, 1.0F);
            const float r = std::clamp(static_cast<float>(c.redF()), 0.0F, 1.0F) * a;
            const float g = std::clamp(static_cast<float>(c.greenF()), 0.0F, 1.0F) * a;
            const float b = std::clamp(static_cast<float>(c.blueF()), 0.0F, 1.0F) * a;
            return SRgba8{
                static_cast<unsigned char>(std::lround(r * 255.0F)),
                static_cast<unsigned char>(std::lround(g * 255.0F)),
                static_cast<unsigned char>(std::lround(b * 255.0F)),
                static_cast<unsigned char>(std::lround(a * 255.0F)),
            };
        }

        [[nodiscard]] QSGGeometry::ColoredPoint2D makeVertex(float x, float y, SRgba8 color) noexcept {
            QSGGeometry::ColoredPoint2D v{};
            v.set(x, y, color.r, color.g, color.b, color.a);
            return v;
        }

        void appendQuad(std::vector<QSGGeometry::ColoredPoint2D>& verts, const QSGGeometry::ColoredPoint2D& p0, const QSGGeometry::ColoredPoint2D& p1,
                        const QSGGeometry::ColoredPoint2D& p2, const QSGGeometry::ColoredPoint2D& p3) {
            verts.push_back(p0);
            verts.push_back(p1);
            verts.push_back(p2);
            verts.push_back(p0);
            verts.push_back(p2);
            verts.push_back(p3);
        }

        void appendDisk(std::vector<QSGGeometry::ColoredPoint2D>& verts, double cx, double cy, double radius, const QColor& color, int steps) {
            if (radius <= 0.5 || steps < 8)
                return;
            const SRgba8 solid = premultiply(color);
            const SRgba8 clear{0, 0, 0, 0};
            const double innerR = std::max(0.0, radius - 0.65);
            const double outerR = radius + 0.5;
            const auto   center = makeVertex(static_cast<float>(cx), static_cast<float>(cy), solid);

            for (int i = 0; i < steps; ++i) {
                const double a0 = (kTwoPi * static_cast<double>(i)) / static_cast<double>(steps);
                const double a1 = (kTwoPi * static_cast<double>(i + 1)) / static_cast<double>(steps);
                const double c0 = std::cos(a0);
                const double s0 = std::sin(a0);
                const double c1 = std::cos(a1);
                const double s1 = std::sin(a1);

                const auto   i0 = makeVertex(static_cast<float>(cx + c0 * innerR), static_cast<float>(cy + s0 * innerR), solid);
                const auto   i1 = makeVertex(static_cast<float>(cx + c1 * innerR), static_cast<float>(cy + s1 * innerR), solid);
                const auto   o0 = makeVertex(static_cast<float>(cx + c0 * outerR), static_cast<float>(cy + s0 * outerR), clear);
                const auto   o1 = makeVertex(static_cast<float>(cx + c1 * outerR), static_cast<float>(cy + s1 * outerR), clear);

                verts.push_back(center);
                verts.push_back(i0);
                verts.push_back(i1);
                appendQuad(verts, i0, o0, o1, i1);
            }
        }

        void appendAnnularStrip(std::vector<QSGGeometry::ColoredPoint2D>& verts, double cx, double cy, double rInner, double rOuter, double a0, double a1, SRgba8 innerColor,
                                SRgba8 outerColor, int steps) {
            if (rOuter <= rInner || a1 <= a0 || steps <= 0)
                return;
            for (int i = 0; i < steps; ++i) {
                const double t0 = a0 + (a1 - a0) * (static_cast<double>(i) / static_cast<double>(steps));
                const double t1 = a0 + (a1 - a0) * (static_cast<double>(i + 1) / static_cast<double>(steps));
                const double c0 = std::cos(t0);
                const double s0 = std::sin(t0);
                const double c1 = std::cos(t1);
                const double s1 = std::sin(t1);

                const auto   p0 = makeVertex(static_cast<float>(cx + c0 * rInner), static_cast<float>(cy + s0 * rInner), innerColor);
                const auto   p1 = makeVertex(static_cast<float>(cx + c0 * rOuter), static_cast<float>(cy + s0 * rOuter), outerColor);
                const auto   p2 = makeVertex(static_cast<float>(cx + c1 * rOuter), static_cast<float>(cy + s1 * rOuter), outerColor);
                const auto   p3 = makeVertex(static_cast<float>(cx + c1 * rInner), static_cast<float>(cy + s1 * rInner), innerColor);
                appendQuad(verts, p0, p1, p2, p3);
            }
        }

        void appendAnnularWedge(std::vector<QSGGeometry::ColoredPoint2D>& verts, double cx, double cy, double r0, double r1, double a0, double a1, const QColor& fillColor) {
            if (r1 <= r0 || a1 <= a0)
                return;

            // Leave a crisp 1.25px radial/angular separator gap between adjacent segments.
            const double midR    = std::max(1.0, (r0 + r1) * 0.5);
            const double halfGap = 0.625 / midR;
            double       sa0     = a0;
            double       sa1     = a1;
            if ((a1 - a0) < (kTwoPi - 0.001) && (a1 - a0) > (3.0 * halfGap)) {
                sa0 += halfGap;
                sa1 -= halfGap;
            }

            const double arcLen = (sa1 - sa0) * r1;
            const int    steps  = std::max(2, static_cast<int>(std::ceil(arcLen / 3.0)));
            const SRgba8 solid  = premultiply(fillColor);
            const SRgba8 clear{0, 0, 0, 0};

            const double feather = std::min(0.65, (r1 - r0) * 0.25);
            const double ri      = r0 + feather;
            const double ro      = r1 - feather;

            appendAnnularStrip(verts, cx, cy, r0, ri, sa0, sa1, clear, solid, steps);
            appendAnnularStrip(verts, cx, cy, ri, ro, sa0, sa1, solid, solid, steps);
            appendAnnularStrip(verts, cx, cy, ro, r1, sa0, sa1, solid, clear, steps);
        }

        void appendCircleBorder(std::vector<QSGGeometry::ColoredPoint2D>& verts, double cx, double cy, double radius, const QColor& color, int steps) {
            if (radius <= 1.0 || steps < 8)
                return;
            const SRgba8 solid = premultiply(color);
            const SRgba8 clear{0, 0, 0, 0};
            appendAnnularStrip(verts, cx, cy, radius - 0.9, radius - 0.3, 0.0, kTwoPi, clear, solid, steps);
            appendAnnularStrip(verts, cx, cy, radius - 0.3, radius + 0.3, 0.0, kTwoPi, solid, solid, steps);
            appendAnnularStrip(verts, cx, cy, radius + 0.3, radius + 0.9, 0.0, kTwoPi, solid, clear, steps);
        }

    } // namespace

    CDiskUsageChartItem::CDiskUsageChartItem(QQuickItem* parent) : QQuickItem(parent) {
        setFlag(ItemHasContents, true);
    }

    void CDiskUsageChartItem::setSegments(const QVariantList& value) {
        mRawSegments = value;
        mSegments.clear();
        mSegments.reserve(static_cast<std::size_t>(value.size()));
        for (const QVariant& item : value) {
            const QVariantMap map = item.toMap();
            mSegments.push_back(SSegment{
                .depth     = map.value(QStringLiteral("depth")).toInt(),
                .startFrac = map.value(QStringLiteral("start_frac")).toDouble(),
                .endFrac   = map.value(QStringLiteral("end_frac")).toDouble(),
                .colorSlot = map.value(QStringLiteral("color_slot"), -1).toInt(),
            });
        }
        Q_EMIT segmentsChanged();
        update();
    }

    void CDiskUsageChartItem::setHighlightedIndex(int value) {
        if (mHighlightedIndex == value)
            return;
        mHighlightedIndex = value;
        Q_EMIT highlightedIndexChanged();
        update();
    }

    void CDiskUsageChartItem::setHighlight(double value) {
        if (qFuzzyCompare(mHighlight, value))
            return;
        mHighlight = value;
        Q_EMIT highlightChanged();
        update();
    }

    void CDiskUsageChartItem::setAnimate(bool value) {
        if (mAnimate == value)
            return;
        mAnimate = value;
        Q_EMIT themeChanged();
        update();
    }

    void CDiskUsageChartItem::setIsDark(bool value) {
        if (mIsDark == value)
            return;
        mIsDark = value;
        Q_EMIT themeChanged();
        update();
    }

    void CDiskUsageChartItem::setPrimaryColor(const QColor& value) {
        if (mPrimaryColor == value)
            return;
        mPrimaryColor = value;
        Q_EMIT themeChanged();
        update();
    }

    void CDiskUsageChartItem::setSecondaryColor(const QColor& value) {
        if (mSecondaryColor == value)
            return;
        mSecondaryColor = value;
        Q_EMIT themeChanged();
        update();
    }

    void CDiskUsageChartItem::setDangerColor(const QColor& value) {
        if (mDangerColor == value)
            return;
        mDangerColor = value;
        Q_EMIT themeChanged();
        update();
    }

    void CDiskUsageChartItem::setTrackColor(const QColor& value) {
        if (mTrackColor == value)
            return;
        mTrackColor = value;
        Q_EMIT themeChanged();
        update();
    }

    void CDiskUsageChartItem::setSeparatorColor(const QColor& value) {
        if (mSeparatorColor == value)
            return;
        mSeparatorColor = value;
        Q_EMIT themeChanged();
        update();
    }

    void CDiskUsageChartItem::setCenterColor(const QColor& value) {
        if (mCenterColor == value)
            return;
        mCenterColor = value;
        Q_EMIT themeChanged();
        update();
    }

    void CDiskUsageChartItem::setBorderColor(const QColor& value) {
        if (mBorderColor == value)
            return;
        mBorderColor = value;
        Q_EMIT themeChanged();
        update();
    }

    void CDiskUsageChartItem::setOtherColor(const QColor& value) {
        if (mOtherColor == value)
            return;
        mOtherColor = value;
        Q_EMIT themeChanged();
        update();
    }

    void CDiskUsageChartItem::setOtherHighlightColor(const QColor& value) {
        if (mOtherHighlightColor == value)
            return;
        mOtherHighlightColor = value;
        Q_EMIT themeChanged();
        update();
    }

    double CDiskUsageChartItem::cx() const {
        return width() * 0.5;
    }

    double CDiskUsageChartItem::cy() const {
        return height() * 0.5;
    }

    double CDiskUsageChartItem::maxR() const {
        return std::max(24.0, std::min(width(), height()) * 0.5 - 4.0);
    }

    double CDiskUsageChartItem::centerR() const {
        return maxR() * 0.41;
    }

    double CDiskUsageChartItem::ringSpan() const {
        return (maxR() - centerR()) / 3.0;
    }

    int CDiskUsageChartItem::segmentIndexAt(double mx, double my) const {
        const double dx = mx - cx();
        const double dy = my - cy();
        const double r  = std::hypot(dx, dy);
        const double cR = centerR();
        if (r <= cR)
            return -2;
        if (r > maxR())
            return -1;

        const double span = ringSpan();
        if (span <= 0.0)
            return -1;
        const int depth = static_cast<int>(std::floor((r - cR) / span));
        double    ang   = std::fmod(std::atan2(dy, dx) + (kPi * 0.5) + kTwoPi, kTwoPi);
        if (ang < 0.0)
            ang += kTwoPi;
        const double frac = ang / kTwoPi;

        for (std::size_t i = 0; i < mSegments.size(); ++i) {
            const SSegment& seg = mSegments[i];
            if (seg.depth == depth && frac >= seg.startFrac && frac <= seg.endFrac)
                return static_cast<int>(i);
        }
        return -1;
    }

    QColor CDiskUsageChartItem::segmentColor(int slot, int depth, double emphasis) const {
        if (slot < 0 || slot > 1000)
            return emphasis > 0.0 ? mOtherHighlightColor : mOtherColor;

        const double                baseHue = std::max(0.0, static_cast<double>(mPrimaryColor.hslHueF()));
        const std::array<QColor, 8> palette = {
            mPrimaryColor,
            mSecondaryColor,
            mDangerColor,
            QColor::fromHslF(static_cast<float>(std::fmod(baseHue + 0.18, 1.0)), 0.58F, mIsDark ? 0.62F : 0.45F, 1.0F),
            QColor::fromHslF(static_cast<float>(std::fmod(baseHue + 0.36, 1.0)), 0.54F, mIsDark ? 0.60F : 0.44F, 1.0F),
            QColor::fromHslF(static_cast<float>(std::fmod(baseHue + 0.54, 1.0)), 0.55F, mIsDark ? 0.62F : 0.46F, 1.0F),
            QColor::fromHslF(static_cast<float>(std::fmod(baseHue + 0.72, 1.0)), 0.52F, mIsDark ? 0.60F : 0.45F, 1.0F),
            QColor::fromHslF(static_cast<float>(std::fmod(baseHue + 0.86, 1.0)), 0.56F, mIsDark ? 0.62F : 0.46F, 1.0F),
        };

        QColor c = palette[static_cast<std::size_t>(slot) % palette.size()];
        if (depth == 1)
            c = mIsDark ? c.darker(116) : c.lighter(115);
        else if (depth >= 2)
            c = mIsDark ? c.darker(130) : c.lighter(128);

        if (emphasis > 0.0)
            c = c.lighter(static_cast<int>(std::lround(100.0 + 18.0 * emphasis)));
        return c;
    }

    void CDiskUsageChartItem::geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) {
        QQuickItem::geometryChange(newGeometry, oldGeometry);
        if (newGeometry.size() != oldGeometry.size()) {
            Q_EMIT metricsChanged();
            update();
        }
    }

    QSGNode* CDiskUsageChartItem::updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData* data) {
        Q_UNUSED(data);
        auto* node = static_cast<QSGGeometryNode*>(oldNode);
        if (node == nullptr) {
            auto created = std::make_unique<QSGGeometryNode>();
            auto geom    = std::make_unique<QSGGeometry>(QSGGeometry::defaultAttributes_ColoredPoint2D(), 0);
            geom->setDrawingMode(QSGGeometry::DrawTriangles);
            auto mat = std::make_unique<QSGVertexColorMaterial>();
            created->setGeometry(geom.release());
            created->setFlag(QSGNode::OwnsGeometry);
            created->setMaterial(mat.release());
            created->setFlag(QSGNode::OwnsMaterial);
            node = created.release();
        }

        std::vector<QSGGeometry::ColoredPoint2D> verts;
        const double                             w = width();
        const double                             h = height();
        if (w > 2.0 && h > 2.0) {
            const double cX   = cx();
            const double cY   = cy();
            const double mR   = maxR();
            const double cR   = centerR();
            const double span = ringSpan();

            verts.reserve(2048);
            appendDisk(verts, cX, cY, mR - 1.0, mTrackColor, 72);

            for (std::size_t i = 0; i < mSegments.size(); ++i) {
                const SSegment& seg      = mSegments[i];
                const double    emphasis = (static_cast<int>(i) == mHighlightedIndex) ? mHighlight : 0.0;
                const double    spread   = mAnimate ? emphasis * 0.8 : 0.0;
                const double    r0       = cR + static_cast<double>(seg.depth) * span + 1.5 - spread;
                const double    r1       = cR + static_cast<double>(seg.depth + 1) * span - 1.5 + spread;
                if (r1 <= r0)
                    continue;
                const double a0 = -(kPi * 0.5) + seg.startFrac * kTwoPi;
                const double a1 = -(kPi * 0.5) + seg.endFrac * kTwoPi;
                if (a1 <= a0)
                    continue;
                appendAnnularWedge(verts, cX, cY, r0, r1, a0, a1, segmentColor(seg.colorSlot, seg.depth, emphasis));
            }

            const double hubR = std::max(4.0, cR - 2.0);
            appendDisk(verts, cX, cY, hubR, mCenterColor, 56);
            appendCircleBorder(verts, cX, cY, hubR, mBorderColor, 56);
        }

        QSGGeometry* geometry = node->geometry();
        geometry->allocate(static_cast<int>(verts.size()));
        if (!verts.empty())
            std::ranges::copy(verts, geometry->vertexDataAsColoredPoint2D());
        node->markDirty(QSGNode::DirtyGeometry);
        return node;
    }

} // namespace loaf
