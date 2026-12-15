// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "autoconnector.h"

#include "common/log.h"

using namespace cooperation_core;

AutoConnector::AutoConnector(const Actions &actions, QObject *parent)
    : QObject(parent), acts(actions)
{
    timer.setSingleShot(true);
    connect(&timer, &QTimer::timeout, this, &AutoConnector::attempt);
}

void AutoConnector::setRetryInterval(int seconds)
{
    retryMs = seconds * 1000;
}

void AutoConnector::start()
{
    failures = 0;
    noResponses = 0;
    noticed = false;
    outage = false;
    setState(Waiting);
    waitFor(ImmediateDelayMs);
}

void AutoConnector::stop()
{
    timer.stop();
    setState(Idle);
}

void AutoConnector::onConnected()
{
    if (st == Idle)
        return;
    timer.stop();
    const bool wasOutage = outage;
    failures = 0;
    noResponses = 0;
    noticed = false;
    outage = false;
    setState(Connected);
    if (wasOutage)
        emit reconnected();
}

void AutoConnector::onUnreachable()
{
    if (st == Idle)
        return;
    ++failures;
    outage = true;
    if (failures >= WaitingNoticeThreshold && !noticed) {
        noticed = true;
        emit waitingTooLong();
    }
    setState(Waiting);
    waitFor(retryMs);
}

void AutoConnector::onNoResponse()
{
    if (st == Idle)
        return;
    const int delay = noResponseDelayMs();
    ++noResponses;
    setState(Waiting);
    waitFor(delay);
}

void AutoConnector::onRefused()
{
    LOG << "Auto connect paused: request refused by peer";
    stop();
}

void AutoConnector::onPeerDisconnected()
{
    LOG << "Auto connect paused: peer stopped the session";
    stop();
}

void AutoConnector::onLocalDisconnected()
{
    LOG << "Auto connect paused: local user stopped the session";
    stop();
}

void AutoConnector::onNetworkLost()
{
    if (st == Idle)
        return;
    outage = true;
    setState(Waiting);
    waitFor(ImmediateDelayMs);
}

void AutoConnector::onPeerOnline()
{
    // Keep the backoff after an unanswered request, otherwise discovery
    // broadcasts would flood the peer with confirmation notices.
    if (st == Waiting && noResponses == 0 && timer.remainingTime() > ImmediateDelayMs)
        waitFor(ImmediateDelayMs);
}

void AutoConnector::setState(State s)
{
    if (st == s)
        return;
    st = s;
    emit stateChanged(s);
}

void AutoConnector::waitFor(int ms)
{
    timer.start(ms);
}

void AutoConnector::attempt()
{
    if (st == Requesting) {
        // No result arrived in time; treat it like an unanswered request.
        WLOG << "Auto connect request got no result, retry later";
        onNoResponse();
        return;
    }
    if (st != Waiting)
        return;

    if (acts.canConnect && !acts.canConnect()) {
        DLOG << "Auto connect skipped: busy";
        waitFor(retryMs);
        return;
    }

    LOG << "Auto connecting to remembered device";
    setState(Requesting);
    timer.start(RequestWatchdogMs);
    if (acts.connect)
        acts.connect();
}

int AutoConnector::noResponseDelayMs() const
{
    static const int delays[] { 30, 60, 120, 300 };
    const int last = static_cast<int>(sizeof(delays) / sizeof(delays[0])) - 1;
    return delays[noResponses < last ? noResponses : last] * 1000;
}
