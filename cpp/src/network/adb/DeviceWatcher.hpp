#pragma once

#include "qbytearray.h"
#include "qobject.h"

class QTcpSocket;

namespace loaf {

    // Event-driven watcher for the local ADB server (`host:track-devices` on 127.0.0.1:5037).
    // Zero polling: connects when `adb` is present and emits `devicesChanged` on server push frames.
    // Ownership: Qt parent-child (owned by CDeviceWatcher).
    class CAdbDeviceWatcher : public QObject {
        Q_OBJECT

      public:
        explicit CAdbDeviceWatcher(QObject* parent = nullptr);
        ~CAdbDeviceWatcher() override;

        void ensureConnected();

      signals:
        void devicesChanged();

      private slots:
        void onConnected();
        void onReadyRead();
        void onDisconnected();

      private:
        QTcpSocket* mSocket = nullptr;
        QByteArray  mBuffer;
        QByteArray  mLastPayload;
        bool        mSawOkay         = false;
        bool        mHasInitialFrame = false;
    };

} // namespace loaf
