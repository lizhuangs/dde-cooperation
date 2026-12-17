// SPDX-FileCopyrightText: 2023 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef COOPERATIONMANAGER_P_H
#define COOPERATIONMANAGER_P_H

#include "discover/deviceinfo.h"
#include "dialogs/cooperationtaskdialog.h"

#include "net/cooconstrants.h"
#include "autoconnector.h"

#ifdef linux
#    include <QDBusInterface>
#    include <net/linux/noticeutil.h>
#endif
#include <QElapsedTimer>
#include <QTimer>

namespace cooperation_core {

class ShareHelper;
class ShareHelperPrivate : public QObject
{
    Q_OBJECT
public:
    explicit ShareHelperPrivate(ShareHelper *qq);

    CooperationTaskDialog *taskDialog();
    void initConnect();
    void notifyMessage(const QString &body, const QStringList &actions, int expireTimeout);
    void reportConnectionData();

    // barrier client startup: direct first, tunnel fallback
    void startClientBarrier();
    void probeBarrierServer(const QString &ip, int attemptsLeft);
    void startTunnelBarrier(const QString &ip);

    // remembered connection
    void initAutoConnect();
    bool canAutoConnect() const;
    // Keep barriers listening while waiting for the remembered client, so it
    // can connect before its user logs in (e.g. from the login screen).
    void updateStandbyServer();
    bool standbyServer { false };
    bool waitingNotice { false };
    void closeWaitingNotice();
    void autoConnect();
    void refreshAutoConnectState();
    void saveRemembered(int role, const QString &ip, const QString &name, const QString &print);
    // Shared cleanup for disconnect, heartbeat timeout and auto accept rollback.
    void resetSession(bool peerOffline = false);
    // Shows the fail page, or only logs it during a silent auto request.
    void showFailPage(const QString &title, const QString &msg, bool retry);

public Q_SLOTS:
    void onActionTriggered(const QString &action);
    void stopCooperation();
    void cancelShareApply();
    void onAppAttributeChanged(const QString &group, const QString &key, const QVariant &value);

public:
    ShareHelper *q;

    CooperationTaskDialog *ctDialog { nullptr };

    bool isRecvMode { true };
    bool isReplied { false };
    bool isTimeout { false };

    QTimer confirmTimer;
    QTimer barrierReadyTimer;

    // 对端是否支持反向隧道（来自 APPLY_SHARE 的第四个字段）
    bool peerSupportsTunnel { false };
    // 当前 barrier 隧道使用的本地端口，0 表示直连
    quint16 tunnelPort { 0 };
    bool useTunnel { false };

    // 作为接收方时，发送方的ip
    QString senderDeviceIp;
    // 作为发送方时，为接收方设备信息；作为接收方时，为发送方设备信息
    DeviceInfoPointer targetDeviceInfo { nullptr };
    QString targetDevName;
    QString recvServerPrint { "" };
    QString selfFingerPrint { "" };

    AutoConnector *autoConnector { nullptr };
    // The current outgoing request was started by the auto connector.
    bool silent { false };
    // When the last incoming request arrived (receive side).
    QElapsedTimer recvRequestAt;
    // Rolls back an auto accepted session whose barrier never connected.
    QTimer autoAcceptGuard;

#ifdef __linux__
    NoticeUtil *notice { nullptr };
#endif
};

}   // namespace cooperation_core

#endif   // COOPERATIONMANAGER_P_H
