// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <gtest/gtest.h>

#include "utils/rememberedconnection.h"
#include "net/helper/autoconnector.h"

using namespace cooperation_core;

namespace {
RememberedConnection makeRecord(RememberedConnection::Role role, const QString &ip)
{
    RememberedConnection rec;
    rec.role = role;
    rec.ip = ip;
    rec.deviceName = QStringLiteral("peer");
    rec.fingerprint = QStringLiteral("v2:sha256:abc");
    rec.retryInterval = 20;
    return rec;
}
}   // namespace

TEST(RememberedConnectionTest, SaveThenLoadKeepsFields)
{
    RememberedConnection::save(makeRecord(RememberedConnection::Server, "10.0.0.2"));
    const auto rec = RememberedConnection::load();
    EXPECT_EQ(rec.role, RememberedConnection::Server);
    EXPECT_EQ(rec.ip, QStringLiteral("10.0.0.2"));
    EXPECT_EQ(rec.deviceName, QStringLiteral("peer"));
    EXPECT_EQ(rec.fingerprint, QStringLiteral("v2:sha256:abc"));
    EXPECT_EQ(rec.retryInterval, 20);
    RememberedConnection::clear();
}

TEST(RememberedConnectionTest, SaveOverwritesPreviousRecord)
{
    RememberedConnection::save(makeRecord(RememberedConnection::Server, "10.0.0.2"));
    RememberedConnection::save(makeRecord(RememberedConnection::Client, "10.0.0.3"));
    const auto rec = RememberedConnection::load();
    EXPECT_EQ(rec.role, RememberedConnection::Client);
    EXPECT_EQ(rec.ip, QStringLiteral("10.0.0.3"));
    RememberedConnection::clear();
}

TEST(RememberedConnectionTest, AllowAutoAcceptWhenAllMatch)
{
    const auto rec = makeRecord(RememberedConnection::Client, "10.0.0.2");
    EXPECT_TRUE(rec.allowAutoAccept("10.0.0.2", "v2:sha256:abc"));
}

TEST(AutoConnectorTest, WaitingAttemptCallsConnect)
{
    int calls = 0;
    AutoConnector ac({ [] { return true; }, [&calls] { ++calls; } });
    ac.start();
    EXPECT_EQ(ac.state(), AutoConnector::Waiting);
    ac.attempt();   // what the timer does when it fires
    EXPECT_EQ(calls, 1);
    EXPECT_EQ(ac.state(), AutoConnector::Requesting);
}

TEST(AutoConnectorTest, ConfirmThenPingOutThenRefuse)
{
    AutoConnector ac({ [] { return true; }, [] {} });
    ac.start();
    ac.attempt();
    ac.onConnected();
    EXPECT_EQ(ac.state(), AutoConnector::Connected);
    ac.onNetworkLost();
    EXPECT_EQ(ac.state(), AutoConnector::Waiting);
    ac.attempt();
    ac.onRefused();
    EXPECT_EQ(ac.state(), AutoConnector::Idle);
}

TEST(AutoConnectorTest, NoResponseBacksOff)
{
    AutoConnector ac({ [] { return true; }, [] {} });
    ac.start();
    const int expected[] { 30, 60, 120, 300, 300 };
    for (int sec : expected) {
        ac.attempt();
        ac.onNoResponse();
        EXPECT_EQ(ac.timer.interval(), sec * 1000);
    }
}
