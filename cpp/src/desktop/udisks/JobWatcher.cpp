#include "JobWatcher.hpp"

#include "../../utils/DbusUtil.hpp"

#include "qdbusargument.h"
#include "qdbusconnection.h"
#include "qdbusextratypes.h"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <vector>

namespace loaf {

    namespace {

        double computeEtaSeconds(std::uint64_t expectedEndTimeUsec) {
            if (expectedEndTimeUsec == 0)
                return -1.0;
            const auto nowUsec = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::system_clock::now().time_since_epoch()).count());
            if (expectedEndTimeUsec <= nowUsec)
                return 0.0;
            return static_cast<double>(expectedEndTimeUsec - nowUsec) / 1'000'000.0;
        }

    } // namespace

    CUdisksJobWatcher::CUdisksJobWatcher(std::string targetObjectPath, TJobUpdateFn onUpdate, QObject* parent) :
        QObject(parent), mTargetObjectPath(std::move(targetObjectPath)), mOnUpdate(std::move(onUpdate)) {}

    CUdisksJobWatcher::~CUdisksJobWatcher() {
        stop();
    }

    void CUdisksJobWatcher::start() {
        if (mConnected)
            return;
        QDBusConnection bus = QDBusConnection::systemBus();
        if (!bus.isConnected())
            return;
        bus.connect(QStringLiteral("org.freedesktop.UDisks2"), QStringLiteral("/org/freedesktop/UDisks2"), QStringLiteral("org.freedesktop.DBus.ObjectManager"),
                    QStringLiteral("InterfacesAdded"), this, SLOT(onInterfacesAdded(QDBusMessage)));
        bus.connect(QStringLiteral("org.freedesktop.UDisks2"), QString{}, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"), this,
                    SLOT(onPropertiesChanged(QDBusMessage)));
        mConnected = true;
    }

    void CUdisksJobWatcher::stop() {
        if (!mConnected)
            return;
        QDBusConnection bus = QDBusConnection::systemBus();
        bus.disconnect(QStringLiteral("org.freedesktop.UDisks2"), QStringLiteral("/org/freedesktop/UDisks2"), QStringLiteral("org.freedesktop.DBus.ObjectManager"),
                       QStringLiteral("InterfacesAdded"), this, SLOT(onInterfacesAdded(QDBusMessage)));
        bus.disconnect(QStringLiteral("org.freedesktop.UDisks2"), QString{}, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"), this,
                       SLOT(onPropertiesChanged(QDBusMessage)));
        mConnected = false;
    }

    void CUdisksJobWatcher::onInterfacesAdded(const QDBusMessage& message) {
        if (message.arguments().size() < 2)
            return;
        const std::string objPath = message.arguments().at(0).value<QDBusObjectPath>().path().toStdString();
        if (!objPath.starts_with("/org/freedesktop/UDisks2/jobs/"))
            return;
        const QVariant second = message.arguments().at(1);
        if (second.userType() != qMetaTypeId<QDBusArgument>())
            return;

        const QDBusArgument ifaces = second.value<QDBusArgument>();
        ifaces.beginMap();
        while (!ifaces.atEnd()) {
            ifaces.beginMapEntry();
            QString     ifaceName;
            QVariantMap props;
            ifaces >> ifaceName >> props;
            ifaces.endMapEntry();
            if (ifaceName == QLatin1StringView("org.freedesktop.UDisks2.Job")) {
                for (const QDBusObjectPath& objQ : demarshalObjectPathList(props.value(QStringLiteral("Objects")))) {
                    const std::string obj = objQ.path().toStdString();
                    if (obj == mTargetObjectPath || obj.starts_with(mTargetObjectPath)) {
                        mActiveJobPath = objPath;
                        inspectJobProperties(objPath, props);
                        break;
                    }
                }
            }
        }
        ifaces.endMap();
    }

    void CUdisksJobWatcher::onPropertiesChanged(const QDBusMessage& message) {
        if (mActiveJobPath.empty() || message.path().toStdString() != mActiveJobPath || message.arguments().size() < 2)
            return;
        if (message.arguments().at(0).toString() != QLatin1StringView("org.freedesktop.UDisks2.Job"))
            return;
        const QVariant changed = message.arguments().at(1);
        if (changed.userType() != qMetaTypeId<QDBusArgument>())
            return;
        QVariantMap props;
        changed.value<QDBusArgument>() >> props;
        inspectJobProperties(mActiveJobPath, props);
    }

    void CUdisksJobWatcher::inspectJobProperties(const std::string& jobPath, const QVariantMap& props) {
        if (!mOnUpdate)
            return;
        double progress = -1.0;
        if (props.contains(QStringLiteral("Progress"))) {
            const double raw = props.value(QStringLiteral("Progress")).toDouble();
            if (!props.contains(QStringLiteral("ProgressValid")) || props.value(QStringLiteral("ProgressValid")).toBool()) {
                if (std::isfinite(raw) && raw >= 0.0 && raw <= 1.0)
                    progress = raw;
            }
        }
        const double rate       = props.contains(QStringLiteral("Rate")) ? static_cast<double>(props.value(QStringLiteral("Rate")).toULongLong()) : 0.0;
        const double eta        = props.contains(QStringLiteral("ExpectedEndTime")) ? computeEtaSeconds(props.value(QStringLiteral("ExpectedEndTime")).toULongLong()) : -1.0;
        const bool   cancelable = props.value(QStringLiteral("Cancelable"), true).toBool();
        mOnUpdate(jobPath, progress, rate, eta, cancelable);
    }

} // namespace loaf
