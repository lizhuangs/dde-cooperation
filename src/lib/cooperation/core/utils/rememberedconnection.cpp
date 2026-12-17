// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "rememberedconnection.h"

#include "configs/settings/configmanager.h"
#include "configs/settings/settings.h"
#include "common/log.h"

using namespace cooperation_core;

namespace {
bool gAutoConnecting = false;

QString readString(const char *key)
{
    return ConfigManager::instance()->appAttribute(RememberedGroup, key).toString();
}
}   // namespace

GreeterConnection::GreeterConnection()
{
    handshake.setSingleShot(true);
    connect(&handshake, &QTimer::timeout, this, [this] { setState(peer, Offline); });
}

GreeterConnection &GreeterConnection::instance()
{
    static GreeterConnection connection;
    return connection;
}

void GreeterConnection::setState(const QString &ip, State next)
{
    if (ip.isEmpty() || stateFor(ip) == next)
        return;
    const QString previous = peer;
    handshake.stop();
    peer = ip;
    state = next;
    if (next == Connecting)
        handshake.start(10000);
    if (!previous.isEmpty() && previous != peer)
        emit changed(previous);
    emit changed(peer);
}

bool RememberedConnection::allowAutoAccept(const QString &peerIp, const QString &peerPrint) const
{
    return isClientOf(peerIp) && !fingerprint.isEmpty() && peerPrint == fingerprint;
}

RememberedConnection RememberedConnection::load()
{
    RememberedConnection record;
    const QString role = readString(RememberedRoleKey);
    if (role == QLatin1String(RememberedRoleServer))
        record.role = Server;
    else if (role == QLatin1String(RememberedRoleClient))
        record.role = Client;

    record.ip = readString(RememberedIpKey);
    record.deviceName = readString(RememberedNameKey);
    record.fingerprint = readString(RememberedPrintKey);

    bool ok = false;
    int interval = ConfigManager::instance()->appAttribute(RememberedGroup, RememberedIntervalKey).toInt(&ok);
    if (!ok || interval < MinRetryInterval || interval > MaxRetryInterval)
        interval = DefaultRetryInterval;
    record.retryInterval = interval;

    if (!record.isValid())
        record.role = None;
    return record;
}

void RememberedConnection::save(const RememberedConnection &record)
{
    if (!record.isValid()) {
        WLOG << "Refuse to save an invalid remembered connection";
        return;
    }

    const char *role = record.role == Server ? RememberedRoleServer : RememberedRoleClient;
    auto cfg = ConfigManager::instance();
    cfg->setAppAttribute(RememberedGroup, RememberedRoleKey, QString(role));
    cfg->setAppAttribute(RememberedGroup, RememberedIpKey, record.ip);
    cfg->setAppAttribute(RememberedGroup, RememberedNameKey, record.deviceName);
    cfg->setAppAttribute(RememberedGroup, RememberedPrintKey, record.fingerprint);
    cfg->setAppAttribute(RememberedGroup, RememberedIntervalKey, record.retryInterval);
    cfg->syncAppAttribute();
    // The fingerprint is intentionally not logged.
    LOG << "Remembered connection saved, role: " << role << " ip: " << record.ip.toStdString();
}

void RememberedConnection::clear()
{
    const auto record = load();
    ConfigManager::instance()->appSetting()->removeGroup(RememberedGroup);
    ConfigManager::instance()->syncAppAttribute();
    GreeterConnection::instance().setState(record.ip, GreeterConnection::Offline);
    LOG << "Remembered connection cleared";
}

bool RememberedConnection::autoConnecting()
{
    return gAutoConnecting;
}

void RememberedConnection::setAutoConnecting(bool on)
{
    gAutoConnecting = on;
}
