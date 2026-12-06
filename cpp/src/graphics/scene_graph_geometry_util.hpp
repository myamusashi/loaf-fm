#pragma once

#include "qcolor.h"
#include "qsggeometry.h"

#include <vector>

class QSGGeometryNode;

namespace loaf {

    void appendRoundedRect(std::vector<QSGGeometry::Point2D>& vertices, float x, float y, float width, float height, float radius, int steps);
    void updateFlatColorGeometryNode(QSGGeometryNode* node, const std::vector<QSGGeometry::Point2D>& vertices, const QColor& color);

} // namespace loaf
