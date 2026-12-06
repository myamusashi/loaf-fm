#include "qr_code_item.hpp"

#include "qr_encoder.hpp"
#include "scene_graph_geometry_util.hpp"

#include "qsggeometry.h"
#include "qsgnode.h"

#include <algorithm>
#include <string_view>
#include <vector>

namespace loaf {
    namespace {

        constexpr int kCornerArcSteps = 4;

        bool          inFinder(int x, int y, int n) {
            return (x < 7 && y < 7) || (x >= n - 7 && y < 7) || (x < 7 && y >= n - 7);
        }

    } // namespace

    CQrCodeItem::CQrCodeItem(QQuickItem* parent) : QQuickItem(parent) {
        setFlag(ItemHasContents, true);
    }

    void CQrCodeItem::setText(const QString& value) {
        if (mText == value)
            return;
        mText = value;
        encodeFromText();
        Q_EMIT textChanged();
        update();
    }

    void CQrCodeItem::setMatrix(const QVariantMap& value) {
        if (mMatrix == value)
            return;
        mMatrix     = value;
        mMatrixSize = value.value(QStringLiteral("size")).toInt();
        mMatrixBits = value.value(QStringLiteral("bits")).toString();
        Q_EMIT matrixChanged();
        update();
    }

    void CQrCodeItem::setQuietModules(int value) {
        if (mQuietModules == value)
            return;
        mQuietModules = value;
        Q_EMIT quietModulesChanged();
        update();
    }

    void CQrCodeItem::setModuleColor(const QColor& value) {
        if (mModuleColor == value)
            return;
        mModuleColor = value;
        Q_EMIT moduleColorChanged();
        update();
    }

    void CQrCodeItem::setCardColor(const QColor& value) {
        if (mCardColor == value)
            return;
        mCardColor = value;
        Q_EMIT cardColorChanged();
        update();
    }

    void CQrCodeItem::encodeFromText() {
        mMatrixSize = 0;
        mMatrixBits.clear();
        if (mText.isEmpty())
            return;
        const QByteArray utf8 = mText.toUtf8();
        const SQrMatrix  qr   = CQrEncoder::encode(std::string_view(utf8.constData(), static_cast<std::size_t>(utf8.size())));
        if (qr.size <= 0)
            return;
        mMatrixSize = qr.size;
        mMatrixBits = QString::fromLatin1(qr.bits.data(), static_cast<qsizetype>(qr.bits.size()));
    }

    void CQrCodeItem::geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) {
        QQuickItem::geometryChange(newGeometry, oldGeometry);
        if (newGeometry.size() != oldGeometry.size())
            update();
    }

    QSGNode* CQrCodeItem::updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData* data) {
        Q_UNUSED(data);
        QSGNode*         root       = oldNode != nullptr ? oldNode : new QSGNode();
        QSGGeometryNode* moduleNode = nullptr;
        QSGGeometryNode* cutoutNode = nullptr;
        QSGGeometryNode* finderNode = nullptr;
        if (root->childCount() == 3) {
            moduleNode = static_cast<QSGGeometryNode*>(root->childAtIndex(0));
            cutoutNode = static_cast<QSGGeometryNode*>(root->childAtIndex(1));
            finderNode = static_cast<QSGGeometryNode*>(root->childAtIndex(2));
        } else {
            root->removeAllChildNodes();
            moduleNode = new QSGGeometryNode();
            cutoutNode = new QSGGeometryNode();
            finderNode = new QSGGeometryNode();
            root->appendChildNode(moduleNode);
            root->appendChildNode(cutoutNode);
            root->appendChildNode(finderNode);
        }

        const int   n    = mMatrixSize;
        const float side = static_cast<float>(std::min(width(), height()));
        if (n <= 0 || mMatrixBits.size() < static_cast<qsizetype>(n) * n || side <= 0.0F) {
            updateFlatColorGeometryNode(moduleNode, {}, mModuleColor);
            updateFlatColorGeometryNode(cutoutNode, {}, mCardColor);
            updateFlatColorGeometryNode(finderNode, {}, mModuleColor);
            return root;
        }

        const int                         quiet = std::max(0, mQuietModules);
        const float                       total = static_cast<float>(n + 2 * quiet);
        const float                       m     = side / total;
        const float                       offX  = (static_cast<float>(width()) - side) * 0.5F + static_cast<float>(quiet) * m;
        const float                       offY  = (static_cast<float>(height()) - side) * 0.5F + static_cast<float>(quiet) * m;

        constexpr std::size_t             kVertsPerRect = static_cast<std::size_t>(kCornerArcSteps + 1) * 4U * 3U;
        std::vector<QSGGeometry::Point2D> moduleVerts;
        std::vector<QSGGeometry::Point2D> cutoutVerts;
        std::vector<QSGGeometry::Point2D> finderInnerVerts;
        moduleVerts.reserve((static_cast<std::size_t>(n) * static_cast<std::size_t>(n) / 2U + 16U) * kVertsPerRect);
        cutoutVerts.reserve(3U * kVertsPerRect);
        finderInnerVerts.reserve(3U * kVertsPerRect);

        const float dotRadius = m * 0.36F;
        const float inset     = m * 0.06F;
        for (int y = 0; y < n; ++y) {
            for (int x = 0; x < n; ++x) {
                if (inFinder(x, y, n))
                    continue;
                if (mMatrixBits.at(static_cast<qsizetype>(y) * n + x) != QLatin1Char('1'))
                    continue;
                appendRoundedRect(moduleVerts, offX + static_cast<float>(x) * m + inset, offY + static_cast<float>(y) * m + inset, m - 2.0F * inset, m - 2.0F * inset, dotRadius,
                                  kCornerArcSteps);
            }
        }

        const auto addFinder = [&](float ox, float oy) {
            appendRoundedRect(moduleVerts, ox, oy, 7.0F * m, 7.0F * m, 2.2F * m, kCornerArcSteps);
            appendRoundedRect(cutoutVerts, ox + m, oy + m, 5.0F * m, 5.0F * m, 1.5F * m, kCornerArcSteps);
            appendRoundedRect(finderInnerVerts, ox + 2.0F * m, oy + 2.0F * m, 3.0F * m, 3.0F * m, 1.0F * m, kCornerArcSteps);
        };

        addFinder(offX, offY);
        addFinder(offX + static_cast<float>(n - 7) * m, offY);
        addFinder(offX, offY + static_cast<float>(n - 7) * m);

        updateFlatColorGeometryNode(moduleNode, moduleVerts, mModuleColor);
        updateFlatColorGeometryNode(cutoutNode, cutoutVerts, mCardColor);
        updateFlatColorGeometryNode(finderNode, finderInnerVerts, mModuleColor);
        return root;
    }

} // namespace loaf
