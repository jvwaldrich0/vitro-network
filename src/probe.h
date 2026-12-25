// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "network.h"

#include <atomic>
#include <functional>

// All that is ever sent, and only after the person asked for it. Every packet of the first two is tied to the interface of
// the network, is refused by the kernel when it would need a router (SO_DONTROUTE), and wouldn't get past one (TTL 1).
namespace Probe
{
using Stop = std::atomic_bool;

struct Device {
    QByteArray mac;
    QList<Ip> ips; // the first one is IPv4
    double delay = -1; // milliseconds; -1: it is there and doesn't answer a ping
    QString host; // as it calls itself
    QString from; // who said that: "mdns", "router" or "windows"
};
struct Found {
    QString trouble; // "", "stopped", "moved" (another network meanwhile), "denied", or why the network is refused
    QList<Device> devices;
    int asked = 0;
};
// Who is there? step says how far it is, from 0 to 1.
Found devices(const Network &network, const Stop &stop, const std::function<void(double)> &step = {});

struct Port {
    int number = 0;
    enum State { Open, Closed, Silent } state = Silent;
};
struct Ports {
    QString trouble; // as above, or "gone": it doesn't answer any more, or something else has its address
    QList<Port> ports;
};
const QList<int> &usual();
Ports ports(const Network &network, const QByteArray &mac, const Ip &ip, const Stop &stop, const std::function<void(double)> &step = {});

struct Pings {
    Ip ip;
    int sent = 0, came = 0;
    double least = -1, middle = -1, most = -1, jitter = -1; // milliseconds
};
struct Quality {
    QString trouble; // "", "stopped", "offline", "denied"
    Pings gateway, world;
    Ip server; // of names
    int asked = 0, answered = 0;
    double firstName = -1, name = -1; // the first answer and the middle one, in milliseconds
};
inline const char World[] = "1.1.1.1", WorldName[] = "one.one.one.one"; // of Cloudflare: the one known host
struct Around { // where it asks; only a test has others
    Ip world = Ip::parse(QStringLiteral("1.1.1.1"));
    int count = 20;
    QString resolver = QStringLiteral("/etc/resolv.conf");
};
Quality quality(const Stop &stop, const std::function<void(double)> &step = {}, const Around &around = {});
// The name of an address on the internet, asked of the server of names of this computer. Empty when it has none.
QString nameOf(const Ip &ip, QString *trouble = nullptr, const QString &resolver = QStringLiteral("/etc/resolv.conf"));
}
