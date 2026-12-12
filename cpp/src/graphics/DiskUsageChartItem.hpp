#pragma once

#include "qcolor.h"
#include "qquickitem.h"
#include "qvariant.h"

#include <vector>

namespace loaf {

    // Scene-graph radial sunburst chart for Disk Usage (replaces QML Canvas).
    // Renders track circle, up to 3 concentric annular rings with feathered AA edges,
    // and center hub in a single QSGGeometryNode (QSGVertexColorMaterial).
    // Ownership: QML-parented QQuickItem; scene-graph node owned by Qt Quick render thread.
    class CDiskUsageChartItem : public QQuickItem {
        Q_OBJECT

        Q_PROPERTY(QVariantList segments READ segments WRITE setSegments NOTIFY segmentsChanged)
        Q_PROPERTY(int highlightedIndex READ highlightedIndex WRITE setHighlightedIndex NOTIFY highlightedIndexChanged)
        Q_PROPERTY(double highlight READ highlight WRITE setHighlight NOTIFY highlightChanged)
        Q_PROPERTY(bool animate READ animate WRITE setAnimate NOTIFY themeChanged)
        Q_PROPERTY(bool isDark READ isDark WRITE setIsDark NOTIFY themeChanged)
        Q_PROPERTY(QColor primaryColor READ primaryColor WRITE setPrimaryColor NOTIFY themeChanged)
        Q_PROPERTY(QColor secondaryColor READ secondaryColor WRITE setSecondaryColor NOTIFY themeChanged)
        Q_PROPERTY(QColor dangerColor READ dangerColor WRITE setDangerColor NOTIFY themeChanged)
        Q_PROPERTY(QColor trackColor READ trackColor WRITE setTrackColor NOTIFY themeChanged)
        Q_PROPERTY(QColor separatorColor READ separatorColor WRITE setSeparatorColor NOTIFY themeChanged)
        Q_PROPERTY(QColor centerColor READ centerColor WRITE setCenterColor NOTIFY themeChanged)
        Q_PROPERTY(QColor borderColor READ borderColor WRITE setBorderColor NOTIFY themeChanged)
        Q_PROPERTY(QColor otherColor READ otherColor WRITE setOtherColor NOTIFY themeChanged)
        Q_PROPERTY(QColor otherHighlightColor READ otherHighlightColor WRITE setOtherHighlightColor NOTIFY themeChanged)

        Q_PROPERTY(double cx READ cx NOTIFY metricsChanged)
        Q_PROPERTY(double cy READ cy NOTIFY metricsChanged)
        Q_PROPERTY(double maxR READ maxR NOTIFY metricsChanged)
        Q_PROPERTY(double centerR READ centerR NOTIFY metricsChanged)
        Q_PROPERTY(double ringSpan READ ringSpan NOTIFY metricsChanged)

      public:
        struct SSegment {
            int    depth     = 0;
            double startFrac = 0.0;
            double endFrac   = 0.0;
            int    colorSlot = -1;
        };

        explicit CDiskUsageChartItem(QQuickItem* parent = nullptr);

        [[nodiscard]] QVariantList segments() const {
            return mRawSegments;
        }
        void              setSegments(const QVariantList& value);

        [[nodiscard]] int highlightedIndex() const {
            return mHighlightedIndex;
        }
        void                 setHighlightedIndex(int value);

        [[nodiscard]] double highlight() const {
            return mHighlight;
        }
        void               setHighlight(double value);

        [[nodiscard]] bool animate() const {
            return mAnimate;
        }
        void               setAnimate(bool value);

        [[nodiscard]] bool isDark() const {
            return mIsDark;
        }
        void                 setIsDark(bool value);

        [[nodiscard]] QColor primaryColor() const {
            return mPrimaryColor;
        }
        void                 setPrimaryColor(const QColor& value);

        [[nodiscard]] QColor secondaryColor() const {
            return mSecondaryColor;
        }
        void                 setSecondaryColor(const QColor& value);

        [[nodiscard]] QColor dangerColor() const {
            return mDangerColor;
        }
        void                 setDangerColor(const QColor& value);

        [[nodiscard]] QColor trackColor() const {
            return mTrackColor;
        }
        void                 setTrackColor(const QColor& value);

        [[nodiscard]] QColor separatorColor() const {
            return mSeparatorColor;
        }
        void                 setSeparatorColor(const QColor& value);

        [[nodiscard]] QColor centerColor() const {
            return mCenterColor;
        }
        void                 setCenterColor(const QColor& value);

        [[nodiscard]] QColor borderColor() const {
            return mBorderColor;
        }
        void                 setBorderColor(const QColor& value);

        [[nodiscard]] QColor otherColor() const {
            return mOtherColor;
        }
        void                 setOtherColor(const QColor& value);

        [[nodiscard]] QColor otherHighlightColor() const {
            return mOtherHighlightColor;
        }
        void                          setOtherHighlightColor(const QColor& value);

        [[nodiscard]] double          cx() const;
        [[nodiscard]] double          cy() const;
        [[nodiscard]] double          maxR() const;
        [[nodiscard]] double          centerR() const;
        [[nodiscard]] double          ringSpan() const;

        [[nodiscard]] Q_INVOKABLE int segmentIndexAt(double mx, double my) const;
        [[nodiscard]] QColor          segmentColor(int slot, int depth, double emphasis) const;

      Q_SIGNALS:
        void segmentsChanged();
        void highlightedIndexChanged();
        void highlightChanged();
        void themeChanged();
        void metricsChanged();

      protected:
        void     geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) override;
        QSGNode* updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData* data) override;

      private:
        QVariantList          mRawSegments;
        std::vector<SSegment> mSegments;
        int                   mHighlightedIndex = -1;
        double                mHighlight        = 0.0;
        bool                  mAnimate          = true;
        bool                  mIsDark           = false;
        QColor                mPrimaryColor{66, 133, 244};
        QColor                mSecondaryColor{100, 116, 139};
        QColor                mDangerColor{220, 53, 69};
        QColor                mTrackColor{240, 240, 244};
        QColor                mSeparatorColor{232, 232, 236};
        QColor                mCenterColor{222, 222, 228};
        QColor                mBorderColor{180, 180, 190};
        QColor                mOtherColor{212, 212, 220};
        QColor                mOtherHighlightColor{160, 160, 170};
    };

} // namespace loaf
