// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "kernel.h"

// A network that this computer is in: one interface with one address of it. It is always read from the kernel,
// never taken from the outside, so there is no way to ask for another range.
struct Network {
    static constexpr int Widest = 512; // addresses that are asked at once

    int link = 0;
    QString interface;
    QByteArray kind; // empty for hardware
    Ip own;
    int prefix = 0;
    Ip gateway; // none when it isn't the way out
    QByteArray gatewayMac; // known once something was sent through it
    // what NetworkManager says, when it is there
    QString label, connection;
    bool wifi = false, open = false; // open: without a password

    bool operator==(const Network &) const = default;
    bool hardware() const { return kind.isEmpty(); }
    QString refused() const; // why it isn't looked through: "tunnel", "public", "alone"; empty when it may be
    bool ether = false;
    quint32 first() const; // of the addresses that are asked
    quint32 last() const;
    bool cut() const; // there are more than those
    bool holds(const Ip &ip) const; // an address of another device in it
    // The same network again: its way out has the same hardware, addresses and connection. Empty when that can't be said.
    QString key() const;
    QString range() const;

    static QList<Network> all(bool names = true); // the one that leads out first
    bool still() const; // the interface has this address, and leads to the same way out
};

namespace Maker
{
QString of(const QByteArray &mac); // from the list of systemd, on this computer
bool shuffled(const QByteArray &mac); // made up by the device, as phones do
QString text(const QByteArray &mac);
}
