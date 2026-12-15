// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AUTOCONNECTOR_H
#define AUTOCONNECTOR_H

#include <QObject>
#include <QTimer>

#include <functional>

namespace cooperation_core {

// Decides when the remembered server side should (re)send a share request.
// It owns no network state; ShareHelper feeds it events and provides the
// actions to check and start a connection.
class AutoConnector : public QObject
{
    Q_OBJECT
public:
    enum State { Idle, Waiting, Requesting, Connected };
    Q_ENUM(State)

    struct Actions
    {
        std::function<bool()> canConnect;   // no session / pending apply / incoming request
        std::function<void()> connect;      // send the share request silently
    };

    static constexpr int ImmediateDelayMs = 1000;
    static constexpr int RequestWatchdogMs = 15 * 1000;
    static constexpr int WaitingNoticeThreshold = 6;

    explicit AutoConnector(const Actions &actions, QObject *parent = nullptr);

    State state() const { return st; }
    void setRetryInterval(int seconds);

    void start();   // begin trying (remembered as server)
    void stop();    // pause until start() is called again

    // results of a request sent by us
    void onConnected();
    void onUnreachable();   // peer offline, busy, or local barrier failed
    void onNoResponse();    // peer did not answer the confirmation
    void onRefused();       // peer user rejected

    // session events
    void onPeerDisconnected();    // peer stopped the session on purpose
    void onLocalDisconnected();   // local user stopped the session
    void onNetworkLost();         // heartbeat timeout
    void onPeerOnline();          // peer discovered on the network

Q_SIGNALS:
    void stateChanged(AutoConnector::State state);
    void waitingTooLong();   // emitted once per outage
    void reconnected();      // emitted when a connection succeeds after an outage

private:
    void setState(State s);
    void waitFor(int ms);
    void attempt();
    int noResponseDelayMs() const;

    Actions acts;
    State st { Idle };
    QTimer timer;
    int retryMs { 10 * 1000 };
    int failures { 0 };
    int noResponses { 0 };
    bool noticed { false };
    bool outage { false };
};

}   // namespace cooperation_core

#endif   // AUTOCONNECTOR_H
