// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef REMEMBEREDCONNECTION_H
#define REMEMBEREDCONNECTION_H

#include <QString>

namespace cooperation_core {

inline constexpr char RememberedGroup[] { "RememberedConnection" };
inline constexpr char RememberedRoleKey[] { "role" };
inline constexpr char RememberedIpKey[] { "ip" };
inline constexpr char RememberedNameKey[] { "deviceName" };
inline constexpr char RememberedPrintKey[] { "fingerprint" };
inline constexpr char RememberedIntervalKey[] { "retryInterval" };

inline constexpr char RememberedRoleServer[] { "server" };
inline constexpr char RememberedRoleClient[] { "client" };

// The single remembered keyboard/mouse sharing peer of this machine.
// Persisted in the app config; at most one record is kept.
struct RememberedConnection
{
    enum Role { None, Server, Client };

    Role role { None };
    QString ip;
    QString deviceName;
    QString fingerprint;
    int retryInterval { 10 };

    static constexpr int DefaultRetryInterval = 10;
    static constexpr int MinRetryInterval = 5;
    static constexpr int MaxRetryInterval = 300;

    bool isValid() const { return role != None && !ip.isEmpty(); }
    bool isServerOf(const QString &peerIp) const { return isValid() && role == Server && ip == peerIp; }
    bool isClientOf(const QString &peerIp) const { return isValid() && role == Client && ip == peerIp; }
    bool isRemembered(const QString &peerIp) const { return isValid() && ip == peerIp; }

    // Whether a share request from peerIp carrying peerPrint may skip the
    // manual confirmation. Requires role=client, same ip and a non-empty
    // identical fingerprint.
    bool allowAutoAccept(const QString &peerIp, const QString &peerPrint) const;

    static RememberedConnection load();
    // Overwrites the previous record.
    static void save(const RememberedConnection &record);
    static void clear();

    // Runtime only (not persisted): whether the auto connector is currently
    // trying to reach the remembered peer. Used by the device card.
    static bool autoConnecting();
    static void setAutoConnecting(bool on);
};

}   // namespace cooperation_core

#endif   // REMEMBEREDCONNECTION_H
