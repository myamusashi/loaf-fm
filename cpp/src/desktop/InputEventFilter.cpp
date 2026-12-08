#include "InputEventFilter.hpp"

#include "qabstractitemmodel.h"
#include "qeasingcurve.h"
#include "qevent.h"
#include "qguiapplication.h"
#include "qinputdevice.h"
#include "qpointingdevice.h"
#include "qquickitem.h"
#include "qquickwindow.h"
#include "qstylehints.h"
#include "qvariantanimation.h"

#include <algorithm>
#include <cmath>

namespace loaf {
    namespace {

        constexpr double kDefaultStrength     = 33.0;
        constexpr double kMaxExtendedStrength = 125.0;
        constexpr double kStepPerLine         = 40.0;
        constexpr int    kSmoothDurationMs    = 160;

        int              systemScrollLines() {
            const auto* hints = QGuiApplication::styleHints();
            const int   lines = hints != nullptr ? hints->wheelScrollLines() : 3;
            return lines > 0 ? lines : 3;
        }

        double minOffsetFor(const QQuickItem* item, bool horizontal) {
            return item->property(horizontal ? "originX" : "originY").toDouble() - item->property(horizontal ? "leftMargin" : "topMargin").toDouble();
        }

        double maxOffsetFor(const QQuickItem* item, bool horizontal) {
            const double minOff = minOffsetFor(item, horizontal);
            const double origin = item->property(horizontal ? "originX" : "originY").toDouble();
            const double extent = item->property(horizontal ? "contentWidth" : "contentHeight").toDouble();
            const double view   = horizontal ? item->width() : item->height();
            const double margin = item->property(horizontal ? "rightMargin" : "bottomMargin").toDouble();
            return std::max(minOff, origin + extent - view + margin);
        }

        bool canScrollAxis(const QQuickItem* item, bool horizontal) {
            return maxOffsetFor(item, horizontal) > minOffsetFor(item, horizontal) + 0.5;
        }

        QQuickItem* findScrollableAt(QQuickItem* parent, const QPointF& localPos, bool horizontal) {
            if (parent == nullptr || !parent->isVisible() || !parent->isEnabled())
                return nullptr;

            const QList<QQuickItem*> children   = parent->childItems();
            const bool               hasCustomZ = std::ranges::any_of(children, [](const QQuickItem* child) { return child != nullptr && std::abs(child->z()) > 1e-6; });

            if (hasCustomZ) {
                std::vector<QQuickItem*> ordered(children.begin(), children.end());
                std::ranges::stable_sort(ordered, [](const QQuickItem* a, const QQuickItem* b) { return a->z() < b->z(); });
                for (qsizetype i = static_cast<qsizetype>(ordered.size()) - 1; i >= 0; --i) {
                    QQuickItem* child = ordered[static_cast<size_t>(i)];
                    if (child == nullptr || !child->isVisible() || !child->isEnabled())
                        continue;
                    const QPointF mapped = parent->mapToItem(child, localPos);
                    if (child->contains(mapped)) {
                        if (QQuickItem* deeper = findScrollableAt(child, mapped, horizontal))
                            return deeper;
                    }
                }
            } else {
                for (qsizetype i = children.size() - 1; i >= 0; --i) {
                    QQuickItem* child = children.at(i);
                    if (child == nullptr || !child->isVisible() || !child->isEnabled())
                        continue;
                    const QPointF mapped = parent->mapToItem(child, localPos);
                    if (child->contains(mapped)) {
                        if (QQuickItem* deeper = findScrollableAt(child, mapped, horizontal))
                            return deeper;
                    }
                }
            }

            if (parent->inherits("QQuickFlickable") && canScrollAxis(parent, horizontal))
                return parent;
            return nullptr;
        }

    } // namespace

    double CInputEventFilter::scrollMultiplier(double strength) {
        const double clamped = std::clamp(strength, 1.0, 100.0);
        // 33% is 1.0x (default speed); above 33% ramps linearly up to 125/33 (~3.79x) at 100%.
        const double extended =
            clamped <= kDefaultStrength ? clamped : kDefaultStrength + (clamped - kDefaultStrength) * (kMaxExtendedStrength - kDefaultStrength) / (100.0 - kDefaultStrength);
        return extended / kDefaultStrength;
    }

    CInputEventFilter::CInputEventFilter(QObject* parent) : QObject(parent), mScrollAnim(new QVariantAnimation(this)) {
        mScrollAnim->setDuration(kSmoothDurationMs);
        mScrollAnim->setEasingCurve(QEasingCurve::OutCubic);

        QObject::connect(mScrollAnim, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
            if (!mScrollTarget || !mScrollTarget->isVisible()) {
                cancelScrollAnimation();
                return;
            }
            const bool   horizontal = mActiveAxis == EAxis::X;
            const char*  prop       = horizontal ? "contentX" : "contentY";
            const double currentVal = mScrollTarget->property(prop).toDouble();
            if (std::abs(currentVal - mLastWrittenOffset) > 0.5) {
                cancelScrollAnimation();
                return;
            }
            const double nextVal = std::clamp(value.toDouble(), minOffsetFor(mScrollTarget, horizontal), maxOffsetFor(mScrollTarget, horizontal));
            mLastWrittenOffset   = nextVal;
            mScrollTarget->setProperty(prop, nextVal);
        });

        QObject::connect(mScrollAnim, &QVariantAnimation::finished, this, [this]() { cancelScrollAnimation(); });
    }

    void CInputEventFilter::setScrollStrength(double value) {
        mScrollStrength = std::clamp(value, 1.0, 100.0);
    }

    void CInputEventFilter::setAnimate(bool value) {
        mAnimate = value;
        if (!mAnimate)
            cancelScrollAnimation();
    }

    void CInputEventFilter::cancelScrollAnimation() {
        if (mScrollAnim != nullptr && mScrollAnim->state() == QAbstractAnimation::Running)
            mScrollAnim->stop();
        for (const auto& conn : mItemConnections)
            QObject::disconnect(conn);
        mItemConnections.clear();
        mScrollTarget.clear();
        mActiveAxis        = EAxis::None;
        mLastWrittenOffset = 0.0;
        mTargetOffset      = 0.0;
    }

    void CInputEventFilter::hookItemSignals(QQuickItem* item) {
        for (const auto& conn : mItemConnections)
            QObject::disconnect(conn);
        mItemConnections.clear();
        if (item == nullptr)
            return;

        mItemConnections.push_back(QObject::connect(item, &QObject::destroyed, this, [this]() { cancelScrollAnimation(); }));
        mItemConnections.push_back(QObject::connect(item, &QQuickItem::visibleChanged, this, [this]() {
            if (mScrollTarget && !mScrollTarget->isVisible())
                cancelScrollAnimation();
        }));

        const QVariant modelVar = item->property("model");
        if (modelVar.isValid()) {
            if (auto* model = modelVar.value<QAbstractItemModel*>()) {
                mItemConnections.push_back(QObject::connect(model, &QAbstractItemModel::modelAboutToBeReset, this, [this]() { cancelScrollAnimation(); }));
                mItemConnections.push_back(QObject::connect(model, &QAbstractItemModel::layoutAboutToBeChanged, this, [this]() { cancelScrollAnimation(); }));
            }
        }
    }

    bool CInputEventFilter::eventFilter(QObject* watched, QEvent* event) {
        const QEvent::Type type = event->type();

        if (type == QEvent::MouseButtonPress) {
            cancelScrollAnimation();
            const auto* me = static_cast<QMouseEvent*>(event);
            if (me->buttons() != Qt::NoButton) {
                mLastDragButtons   = static_cast<int>(me->buttons());
                mLastDragModifiers = static_cast<int>(me->modifiers());
            }
            return false;
        }
        if (type == QEvent::TouchBegin) {
            cancelScrollAnimation();
            return false;
        }
        if (type == QEvent::MouseMove) {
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
            if (type == QEvent::KeyPress) {
                switch (ke->key()) {
                    case Qt::Key_Up:
                    case Qt::Key_Down:
                    case Qt::Key_Left:
                    case Qt::Key_Right:
                    case Qt::Key_PageUp:
                    case Qt::Key_PageDown:
                    case Qt::Key_Home:
                    case Qt::Key_End: cancelScrollAnimation(); break;
                    default: break;
                }
            }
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
            auto* win = qobject_cast<QQuickWindow*>(watched);
            if (win == nullptr || win->contentItem() == nullptr)
                return false;

            auto* we = static_cast<QWheelEvent*>(event);
            if (we->modifiers().testFlag(Qt::ControlModifier)) {
                cancelScrollAnimation();
                int dy = we->angleDelta().y();
                if (dy == 0)
                    dy = we->pixelDelta().y() * 40;
                mAccumulatedZoomDelta += dy;
                if (std::abs(mAccumulatedZoomDelta) >= 120) {
                    const int steps = mAccumulatedZoomDelta / 120;
                    mAccumulatedZoomDelta %= 120;
                    Q_EMIT ctrlScroll(steps > 0 ? 1 : -1);
                }
                we->accept();
                return true;
            }

            mAccumulatedZoomDelta = 0;

            const bool  hasPixelDelta      = we->pixelDelta().x() != 0 || we->pixelDelta().y() != 0;
            const bool  hasAngleDelta      = we->angleDelta().x() != 0 || we->angleDelta().y() != 0;
            const auto* dev                = we->pointingDevice();
            const bool  isExplicitTouchPad = dev != nullptr && dev->type() == QInputDevice::DeviceType::TouchPad;
            const bool  isNotSynthesized   = we->source() == Qt::MouseEventNotSynthesized;
            // Wayland reports wheel/finger source via scroll phase even when sharing a TouchPad device.
            const bool isWayland            = QGuiApplication::platformName().startsWith(QLatin1StringView("wayland"));
            const bool isDiscreteMouseWheel = we->phase() == Qt::NoScrollPhase && hasAngleDelta && (!isExplicitTouchPad || isWayland) && isNotSynthesized;
            const bool isContinuous         = !isDiscreteMouseWheel && (isExplicitTouchPad || hasPixelDelta || we->phase() != Qt::NoScrollPhase);

            if (isContinuous)
                cancelScrollAnimation();

            const int lines = systemScrollLines();
            double    dy    = 0.0;
            double    dx    = 0.0;

            if (isDiscreteMouseWheel) {
                // Discrete wheel: prefer angleDelta so Wayland's 15px axis vector doesn't shrink wheel steps.
                if (we->angleDelta().y() != 0)
                    dy = (static_cast<double>(we->angleDelta().y()) / 120.0) * static_cast<double>(lines) * kStepPerLine;
                else if (we->pixelDelta().y() != 0)
                    dy = static_cast<double>(we->pixelDelta().y()) * (static_cast<double>(lines) / 3.0);

                if (we->angleDelta().x() != 0)
                    dx = (static_cast<double>(we->angleDelta().x()) / 120.0) * static_cast<double>(lines) * kStepPerLine;
                else if (we->pixelDelta().x() != 0)
                    dx = static_cast<double>(we->pixelDelta().x()) * (static_cast<double>(lines) / 3.0);
            } else {
                // Continuous / touchpad: prefer pixelDelta, falling back to angleDelta when pixelDelta is absent.
                if (we->pixelDelta().y() != 0)
                    dy = static_cast<double>(we->pixelDelta().y()) * (static_cast<double>(lines) / 3.0);
                else if (we->angleDelta().y() != 0)
                    dy = (static_cast<double>(we->angleDelta().y()) / 120.0) * static_cast<double>(lines) * kStepPerLine;

                if (we->pixelDelta().x() != 0)
                    dx = static_cast<double>(we->pixelDelta().x()) * (static_cast<double>(lines) / 3.0);
                else if (we->angleDelta().x() != 0)
                    dx = (static_cast<double>(we->angleDelta().x()) / 120.0) * static_cast<double>(lines) * kStepPerLine;
            }

            if (dx == 0.0 && dy == 0.0)
                return false;

            const double factor = scrollMultiplier(mScrollStrength);
            dy *= factor;
            dx *= factor;

            const bool  preferHorizontal = (std::abs(dx) > std::abs(dy)) || (we->modifiers().testFlag(Qt::ShiftModifier) && dx == 0.0 && dy != 0.0);
            QQuickItem* flick            = nullptr;
            EAxis       targetAxis       = EAxis::None;
            double      delta            = 0.0;

            if (preferHorizontal) {
                flick = findScrollableAt(win->contentItem(), we->position(), true);
                if (flick != nullptr) {
                    targetAxis = EAxis::X;
                    delta      = dx != 0.0 ? dx : dy;
                } else if (dy != 0.0) {
                    flick = findScrollableAt(win->contentItem(), we->position(), false);
                    if (flick != nullptr) {
                        targetAxis = EAxis::Y;
                        delta      = dy;
                    }
                }
            } else {
                flick = findScrollableAt(win->contentItem(), we->position(), false);
                if (flick != nullptr && dy != 0.0) {
                    targetAxis = EAxis::Y;
                    delta      = dy;
                } else {
                    flick = findScrollableAt(win->contentItem(), we->position(), true);
                    if (flick != nullptr) {
                        targetAxis = EAxis::X;
                        delta      = dx != 0.0 ? dx : dy;
                    }
                }
            }

            if (flick == nullptr || targetAxis == EAxis::None || delta == 0.0)
                return false;

            const bool   horizontal = targetAxis == EAxis::X;
            const char*  prop       = horizontal ? "contentX" : "contentY";
            const double minOffset  = minOffsetFor(flick, horizontal);
            const double maxOffset  = maxOffsetFor(flick, horizontal);
            const double currentPos = std::clamp(flick->property(prop).toDouble(), minOffset, maxOffset);

            // Touchpad gestures, pixel deltas, and reduced motion scroll immediately.
            if (isContinuous || !mAnimate) {
                cancelScrollAnimation();
                flick->setProperty(prop, std::clamp(currentPos - delta, minOffset, maxOffset));
                we->accept();
                return true;
            }

            if (mScrollTarget != flick || mActiveAxis != targetAxis) {
                cancelScrollAnimation();
                mScrollTarget = flick;
                mActiveAxis   = targetAxis;
                hookItemSignals(flick);
            }

            flick->setProperty(prop, currentPos);

            if (mScrollAnim->state() == QAbstractAnimation::Running && std::abs(currentPos - mLastWrittenOffset) > 0.5) {
                cancelScrollAnimation();
                mScrollTarget = flick;
                mActiveAxis   = targetAxis;
                hookItemSignals(flick);
            }

            double baseTarget = currentPos;
            if (mScrollAnim->state() == QAbstractAnimation::Running) {
                const bool sameDirection = (delta > 0.0 && mTargetOffset < currentPos) || (delta < 0.0 && mTargetOffset > currentPos);
                if (sameDirection)
                    baseTarget = mTargetOffset;
            }

            const double targetPos = std::clamp(baseTarget - delta, minOffset, maxOffset);
            mTargetOffset          = targetPos;
            mLastWrittenOffset     = currentPos;

            mScrollAnim->stop();
            mScrollAnim->setStartValue(currentPos);
            mScrollAnim->setEndValue(targetPos);
            mScrollAnim->start();

            we->accept();
            return true;
        }

        return false;
    }

} // namespace loaf
