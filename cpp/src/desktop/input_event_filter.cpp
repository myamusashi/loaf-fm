#include "input_event_filter.hpp"

#include "qevent.h"
#include "qquickitem.h"
#include "qquickwindow.h"
#include "qtimer.h"

#include <algorithm>
#include <cmath>
#include <functional>

namespace loaf {
    namespace {

        QQuickItem* findFlickableAt(QQuickWindow* window, const QPointF& scenePos) {
            if (window == nullptr || window->contentItem() == nullptr)
                return nullptr;
            std::function<QQuickItem*(QQuickItem*, const QPointF&)> walk = [&](QQuickItem* item, const QPointF& localPos) -> QQuickItem* {
                if (item == nullptr || !item->isVisible() || !item->isEnabled())
                    return nullptr;
                const QList<QQuickItem*> children = item->childItems();
                for (qsizetype i = children.size() - 1; i >= 0; --i) {
                    QQuickItem* child = children.at(i);
                    if (!child->isVisible())
                        continue;
                    const QPointF mapped = item->mapToItem(child, localPos);
                    if (child->contains(mapped)) {
                        if (QQuickItem* deeper = walk(child, mapped))
                            return deeper;
                    }
                }
                if (item->inherits("QQuickFlickable") && item->property("interactive").toBool()) {
                    const double contentH = item->property("contentHeight").toDouble();
                    if (contentH > item->height() + 1.0)
                        return item;
                }
                return nullptr;
            };
            return walk(window->contentItem(), scenePos);
        }

    } // namespace

    CInputEventFilter::CInputEventFilter(QObject* parent) : QObject(parent), mScrollTimer(new QTimer(this)) {
        mScrollTimer->setInterval(16);
        QObject::connect(mScrollTimer, &QTimer::timeout, this, &CInputEventFilter::stepSmoothScroll);
    }

    void CInputEventFilter::setScrollStrength(double value) {
        mScrollStrength = value;
    }

    void CInputEventFilter::setAnimate(bool value) {
        mAnimate = value;
    }

    void CInputEventFilter::cancelScrollAnimation() {
        mScrollTimer->stop();
        mScrollTarget.clear();
        mTargetY = 0.0;
    }

    bool CInputEventFilter::eventFilter(QObject* watched, QEvent* event) {
        const QEvent::Type type = event->type();

        if (type == QEvent::MouseButtonPress || type == QEvent::MouseMove) {
            const auto* me = static_cast<QMouseEvent*>(event);
            if (me->buttons() != Qt::NoButton) {
                mLastDragButtons   = static_cast<int>(me->buttons());
                mLastDragModifiers = static_cast<int>(me->modifiers());
            }
            return false;
        }
        if (type == QEvent::DragEnter || type == QEvent::DragMove) {
            const auto* de = static_cast<QDragMoveEvent*>(event);
            if (de->buttons() != Qt::NoButton)
                mLastDragButtons = static_cast<int>(de->buttons());
            mLastDragModifiers = static_cast<int>(de->modifiers());
            return false;
        }
        if (type == QEvent::Drop) {
            const auto* de = static_cast<QDropEvent*>(event);
            if (de->buttons() != Qt::NoButton)
                mLastDragButtons = static_cast<int>(de->buttons());
            mLastDragModifiers = static_cast<int>(de->modifiers());
            return false;
        }

        if (type == QEvent::KeyPress || type == QEvent::KeyRelease) {
            const auto* ke = static_cast<QKeyEvent*>(event);
            if (ke->key() == Qt::Key_Space && !ke->isAutoRepeat()) {
                const Qt::KeyboardModifiers mods = ke->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier);
                if (type == QEvent::KeyPress && mods == Qt::NoModifier) {
                    if (!mSpaceDown) {
                        mSpaceDown = true;
                        mSpaceTimer.start();
                        Q_EMIT spacePressed();
                    }
                } else if (type == QEvent::KeyRelease && mSpaceDown) {
                    mSpaceDown = false;
                    Q_EMIT spaceReleased(mSpaceTimer.elapsed());
                }
            }
            return false;
        }

        if (type == QEvent::Wheel) {
            const auto* we = static_cast<QWheelEvent*>(event);
            if (we->modifiers().testFlag(Qt::ControlModifier)) {
                const int dy = we->angleDelta().y() != 0 ? we->angleDelta().y() : we->pixelDelta().y();
                if (dy != 0)
                    Q_EMIT ctrlScroll(dy > 0 ? 1 : -1);
                return true;
            }

            // Smooth mouse-wheel scrolling for discrete wheel ticks (leave touchpad pixel scrolling native).
            if (mAnimate && we->phase() == Qt::NoScrollPhase && we->pixelDelta().isNull() && we->angleDelta().y() != 0) {
                if (auto* win = qobject_cast<QQuickWindow*>(watched)) {
                    if (QQuickItem* flick = findFlickableAt(win, we->position())) {
                        const double currentY = flick->property("contentY").toDouble();
                        const double originY  = flick->property("originY").toDouble();
                        const double maxY     = std::max(originY, originY + flick->property("contentHeight").toDouble() - flick->height());
                        const double step     = (static_cast<double>(we->angleDelta().y()) / 120.0) * 110.0 * std::clamp(mScrollStrength, 0.25, 4.0);
                        if (mScrollTarget != flick || !mScrollTimer->isActive()) {
                            mScrollTarget = flick;
                            mTargetY      = currentY;
                        }
                        mTargetY = std::clamp(mTargetY - step, originY, maxY);
                        if (!mScrollTimer->isActive())
                            mScrollTimer->start();
                        return true;
                    }
                }
            }
        }

        return false;
    }

    void CInputEventFilter::stepSmoothScroll() {
        if (!mScrollTarget || !mScrollTarget->isVisible()) {
            cancelScrollAnimation();
            return;
        }
        const double currentY = mScrollTarget->property("contentY").toDouble();
        const double originY  = mScrollTarget->property("originY").toDouble();
        const double maxY     = std::max(originY, originY + mScrollTarget->property("contentHeight").toDouble() - mScrollTarget->height());
        mTargetY              = std::clamp(mTargetY, originY, maxY);
        const double diff     = mTargetY - currentY;
        if (std::abs(diff) < 0.75) {
            mScrollTarget->setProperty("contentY", mTargetY);
            cancelScrollAnimation();
            return;
        }
        mScrollTarget->setProperty("contentY", currentY + diff * 0.28);
    }

} // namespace loaf
