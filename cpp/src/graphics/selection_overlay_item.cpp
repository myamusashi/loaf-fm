#include "selection_overlay_item.hpp"

#include "../fs/file_pane_model.hpp"
#include "../fs/grouped_rows_model.hpp"
#include "scene_graph_geometry_util.hpp"

#include "qsggeometry.h"
#include "qsgnode.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace loaf {

    namespace {

        constexpr int     kCornerArcSteps = 5;

        [[nodiscard]] int groupIndexForRow(const std::vector<CFilePaneModel::SListGroupSpan>& spans, int idx) {
            if (spans.empty())
                return -1;
            auto it = std::upper_bound(spans.begin(), spans.end(), idx, [](int row, const CFilePaneModel::SListGroupSpan& span) { return row < span.start; });
            if (it == spans.begin())
                return -1;
            --it;
            if (idx < it->start || idx >= it->start + it->count)
                return -1;
            return static_cast<int>(std::distance(spans.begin(), it));
        }

    } // namespace

    CSelectionOverlayItem::CSelectionOverlayItem(QQuickItem* parent) : QQuickItem(parent) {
        setFlag(ItemHasContents, true);
    }

    QVariantList CSelectionOverlayItem::rectangles() const {
        QVariantList out;
        out.reserve(static_cast<qsizetype>(mRects.size()));
        for (const QRectF& r : mRects)
            out.append(QVariant::fromValue(r));
        return out;
    }

    void CSelectionOverlayItem::setRectangles(const QVariantList& value) {
        std::vector<QRectF> next;
        next.reserve(static_cast<std::size_t>(value.size()));
        for (const QVariant& v : value) {
            if (v.canConvert<QRectF>()) {
                next.push_back(v.toRectF());
            } else if (v.typeId() == QMetaType::QVariantMap) {
                const QVariantMap m = v.toMap();
                next.emplace_back(m.value(QStringLiteral("x")).toDouble(), m.value(QStringLiteral("y")).toDouble(), m.value(QStringLiteral("width")).toDouble(),
                                  m.value(QStringLiteral("height")).toDouble());
            }
        }
        applyRects(std::move(next));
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

    void CSelectionOverlayItem::clearRectangles() {
        applyRects({});
    }

    void CSelectionOverlayItem::updateGridSelection(QObject* modelObj, int cols, double cellW, double cellH, double contentX, double contentY, double viewportH) {
        const auto* model = qobject_cast<const CFilePaneModel*>(modelObj);
        if (model == nullptr || model->selectedCount() <= 0 || cols <= 0 || cellW <= 0.0 || cellH <= 0.0) {
            applyRects({});
            return;
        }
        const int count = model->itemCount();
        if (count <= 0) {
            applyRects({});
            return;
        }

        const int           r0 = std::max(0, static_cast<int>(std::floor(contentY / cellH)) - 1);
        const int           r1 = std::min((count - 1) / cols, static_cast<int>(std::ceil((contentY + viewportH) / cellH)) + 1);

        std::vector<QRectF> next;
        for (int r = r0; r <= r1; ++r) {
            for (int c = 0; c < cols; ++c) {
                const int idx = r * cols + c;
                if (idx >= count)
                    break;
                if (!model->isRowSelected(idx))
                    continue;
                const double x0 = std::round(static_cast<double>(c) * cellW - contentX);
                const double x1 = std::round(static_cast<double>(c + 1) * cellW - contentX);
                const double y0 = std::round(static_cast<double>(r) * cellH - contentY);
                const double y1 = std::round(static_cast<double>(r + 1) * cellH - contentY);
                next.emplace_back(x0, y0, x1 - x0, y1 - y0);
            }
        }
        applyRects(std::move(next));
    }

    void CSelectionOverlayItem::updateGroupedGridSelection(QObject* modelObj, double cellW, double cellH, double contentY, double viewportH) {
        const auto* model = qobject_cast<const CFilePaneModel*>(modelObj);
        if (model == nullptr || model->selectedCount() <= 0 || cellW <= 0.0 || cellH <= 0.0) {
            applyRects({});
            return;
        }
        const CGroupedRowsModel* gm = model->groupedRowsModelPtr();
        if (gm == nullptr) {
            applyRects({});
            return;
        }
        const auto& rows = gm->rows();
        if (rows.empty()) {
            applyRects({});
            return;
        }

        const double        minY = contentY - cellH;
        const double        maxY = contentY + viewportH + cellH;
        auto                it   = std::lower_bound(rows.begin(), rows.end(), minY,
                                                    [cellH](const CGroupedRowsModel::SVisualRow& row, double threshold) { return (row.y + std::max(row.height, cellH)) < threshold; });
        std::vector<QRectF> next;
        for (; it != rows.end() && it->y <= maxY; ++it) {
            if (it->isHeader)
                continue;
            const double y0 = std::round(it->y - contentY);
            const double y1 = std::round(it->y + cellH - contentY);
            for (int c = 0; c < it->count; ++c) {
                const int idx = it->startIndex + c;
                if (!model->isRowSelected(idx))
                    continue;
                const double x0 = std::round(static_cast<double>(c) * cellW);
                const double x1 = std::round(static_cast<double>(c + 1) * cellW);
                next.emplace_back(x0, y0, x1 - x0, y1 - y0);
            }
        }
        applyRects(std::move(next));
    }

    void CSelectionOverlayItem::updateListSelection(QObject* modelObj, double rowH, double spacing, double sectionHeaderH, double listY, double listWidth, double contentY,
                                                    double originY, double viewportH, int probedFirst, int probedLast, const QVariantMap& materializedYs) {
        const auto* model = qobject_cast<const CFilePaneModel*>(modelObj);
        if (model == nullptr || model->selectedCount() <= 0 || rowH <= 0.0 || listWidth <= 4.0) {
            applyRects({});
            return;
        }
        const int count = model->itemCount();
        if (count <= 0) {
            applyRects({});
            return;
        }

        const double pitch = rowH + spacing;
        if (pitch <= 0.0) {
            applyRects({});
            return;
        }

        const auto&      spans   = model->listGroupSpans();
        const bool       grouped = !spans.empty();
        std::vector<int> visible;

        if (probedFirst >= 0 && probedLast >= probedFirst) {
            const int lo = std::max(0, probedFirst - 1);
            const int hi = std::min(count - 1, probedLast + 1);
            visible.reserve(static_cast<std::size_t>(hi - lo + 1));
            for (int i = lo; i <= hi; ++i)
                visible.push_back(i);
        } else if (grouped) {
            const double topY    = contentY;
            const double bottomY = topY + viewportH;
            for (std::size_t g = 0; g < spans.size(); ++g) {
                const auto&  grp          = spans[g];
                const double headerOffset = originY + static_cast<double>(g + 1) * sectionHeaderH;
                const int    minRow       = std::max(grp.start, static_cast<int>(std::floor((topY - pitch - headerOffset) / pitch)));
                const int    maxRow       = std::min(grp.start + grp.count - 1, static_cast<int>(std::ceil((bottomY + pitch - headerOffset) / pitch)));
                for (int r = minRow; r <= maxRow; ++r)
                    visible.push_back(r);
            }
        } else {
            const double topY    = contentY;
            const double bottomY = topY + viewportH;
            const int    lo      = std::max(0, static_cast<int>(std::floor((topY - originY) / pitch)) - 1);
            const int    hi      = std::min(count - 1, static_cast<int>(std::ceil((bottomY - originY) / pitch)) + 1);
            visible.reserve(static_cast<std::size_t>(hi - lo + 1));
            for (int i = lo; i <= hi; ++i)
                visible.push_back(i);
        }

        if (visible.empty()) {
            applyRects({});
            return;
        }

        std::unordered_map<int, int>    groupOf;
        std::unordered_map<int, double> itemY;
        std::unordered_map<int, bool>   selected;
        groupOf.reserve(visible.size());
        itemY.reserve(visible.size());
        selected.reserve(visible.size());

        for (int idx : visible) {
            if (grouped)
                groupOf.emplace(idx, groupIndexForRow(spans, idx));
            selected.emplace(idx, model->isRowSelected(idx));
            const auto it = materializedYs.constFind(QString::number(idx));
            if (it != materializedYs.constEnd())
                itemY.emplace(idx, it.value().toDouble());
        }

        auto sameGroup = [grouped, &groupOf](int a, int b) -> bool {
            if (!grouped)
                return true;
            const auto ia = groupOf.find(a);
            const auto ib = groupOf.find(b);
            return ia != groupOf.end() && ib != groupOf.end() && ia->second >= 0 && ia->second == ib->second;
        };

        for (std::size_t f = 1; f < visible.size(); ++f) {
            const int fi = visible[f];
            const int fp = visible[f - 1];
            if (!itemY.contains(fi) && fp == fi - 1) {
                const auto itPrev = itemY.find(fp);
                if (itPrev != itemY.end())
                    itemY.emplace(fi, itPrev->second + pitch + (sameGroup(fp, fi) ? 0.0 : sectionHeaderH));
            }
        }
        for (std::size_t b = visible.size() - 1; b > 0; --b) {
            const int bi = visible[b - 1];
            const int bn = visible[b];
            if (!itemY.contains(bi) && bn == bi + 1) {
                const auto itNext = itemY.find(bn);
                if (itNext != itemY.end())
                    itemY.emplace(bi, itNext->second - pitch - (sameGroup(bi, bn) ? 0.0 : sectionHeaderH));
            }
        }

        std::unordered_map<int, double> lyMap;
        lyMap.reserve(visible.size());
        const double baseOffset = listY - contentY;
        for (int idx : visible) {
            double     yVal = 0.0;
            const auto it   = itemY.find(idx);
            if (it != itemY.end()) {
                yVal = it->second;
            } else {
                const int gIdx = grouped ? groupOf[idx] : -1;
                yVal           = originY + static_cast<double>(idx) * pitch + (gIdx >= 0 ? static_cast<double>(gIdx + 1) * sectionHeaderH : 0.0);
            }
            lyMap.emplace(idx, std::round(baseOffset + yVal));
        }

        auto isOn = [&selected](int idx) -> bool {
            const auto it = selected.find(idx);
            return it != selected.end() && it->second;
        };
        auto canJoin = [&isOn, &sameGroup, &lyMap, pitch](int i) -> bool {
            if (i < 0 || !isOn(i) || !isOn(i + 1) || !sameGroup(i, i + 1))
                return false;
            const auto itA = lyMap.find(i);
            const auto itB = lyMap.find(i + 1);
            return itA != lyMap.end() && itB != lyMap.end() && std::abs(itB->second - (itA->second + pitch)) <= 2.0;
        };

        std::vector<QRectF> next;
        const double        x0 = 2.0;
        const double        x1 = listWidth - 2.0;
        for (int idx : visible) {
            if (!isOn(idx))
                continue;
            const double ly   = lyMap[idx];
            const bool   up   = canJoin(idx - 1);
            const bool   down = canJoin(idx);
            const double y0   = up ? ly : ly + 2.0;
            const double y1   = down ? lyMap[idx + 1] : ly + rowH - 2.0;
            next.emplace_back(x0, y0, x1 - x0, y1 - y0);
        }
        applyRects(std::move(next));
    }

    void CSelectionOverlayItem::applyRects(std::vector<QRectF> nextRects) {
        if (mRects == nextRects)
            return;
        mRects = std::move(nextRects);
        Q_EMIT rectanglesChanged();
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
        verts.reserve(mRects.size() * kVertsPerRect);
        const float radius = static_cast<float>(mCornerRadius);
        for (const QRectF& r : mRects) {
            appendRoundedRect(verts, static_cast<float>(r.x()), static_cast<float>(r.y()), static_cast<float>(r.width()), static_cast<float>(r.height()), radius, kCornerArcSteps);
        }

        updateFlatColorGeometryNode(node, verts, mFillColor);
        return node;
    }

} // namespace loaf
