#include "AdbDeviceWatcher.hpp"

#include "AdbService.hpp"

#include "qhostaddress.h"
#include "qtcpsocket.h"

namespace loaf {
    namespace {

        constexpr quint16 kAdbServerPort = 5037;

    } // namespace

    CAdbDeviceWatcher::CAdbDeviceWatcher(QObject* parent) : QObject(parent), mSocket(new QTcpSocket(this)) {
        connect(mSocket, &QTcpSocket::connected, this, &CAdbDeviceWatcher::onConnected);
        connect(mSocket, &QTcpSocket::readyRead, this, &CAdbDeviceWatcher::onReadyRead);
        connect(mSocket, &QTcpSocket::disconnected, this, &CAdbDeviceWatcher::onDisconnected);
        ensureConnected();
    }

    CAdbDeviceWatcher::~CAdbDeviceWatcher() {
        if (mSocket != nullptr) {
            mSocket->disconnect(this);
            mSocket->abort();
        }
    }

    void CAdbDeviceWatcher::ensureConnected() {
        if (mSocket == nullptr || !CAdbService::isAvailable())
            return;
        if (mSocket->state() != QAbstractSocket::UnconnectedState)
            return;
        mBuffer.clear();
        mSawOkay = false;
        mSocket->connectToHost(QHostAddress::LocalHost, kAdbServerPort);
    }

    void CAdbDeviceWatcher::onConnected() {
        if (mSocket == nullptr)
            return;
        mBuffer.clear();
        mSawOkay = false;
        mSocket->write("0012host:track-devices");
    }

    void CAdbDeviceWatcher::onReadyRead() {
        if (mSocket == nullptr)
            return;
        mBuffer.append(mSocket->readAll());

        if (!mSawOkay) {
            if (mBuffer.size() < 4)
                return;
            if (!mBuffer.startsWith("OKAY")) {
                mSocket->abort();
                return;
            }
            mBuffer.remove(0, 4);
            mSawOkay = true;
        }

        while (mBuffer.size() >= 4) {
            bool      ok  = false;
            const int len = mBuffer.left(4).toInt(&ok, 16);
            if (!ok || len < 0 || len > 1024 * 1024) {
                mSocket->abort();
                return;
            }
            if (mBuffer.size() < 4 + len)
                return;
            const QByteArray payload = mBuffer.mid(4, len);
            mBuffer.remove(0, 4 + len);
            if (!mHasInitialFrame) {
                mHasInitialFrame = true;
                if (mLastPayload != payload) {
                    mLastPayload = payload;
                    emit devicesChanged();
                }
            } else if (mLastPayload != payload) {
                mLastPayload = payload;
                emit devicesChanged();
            }
        }
    }

    void CAdbDeviceWatcher::onDisconnected() {
        mBuffer.clear();
        mSawOkay = false;
    }

} // namespace loaf
