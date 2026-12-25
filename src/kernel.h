// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <array>

// An address of either kind. An IPv4 one inside of IPv6 is an IPv4 one.
struct Ip {
    std::array<uchar, 16> bytes{};
    bool six = false;

    static Ip v4(quint32 number);
    static Ip read(const void *bytes, bool six);
    static Ip parse(const QString &text); // not valid when it isn't one
    quint32 number() const { return quint32(bytes[0]) << 24 | quint32(bytes[1]) << 16 | quint32(bytes[2]) << 8 | bytes[3]; }
    bool any() const; // 0.0.0.0 or ::
    bool loopback() const;
    bool group() const; // multicast or broadcast
    bool linkLocal() const;
    bool within(const Ip &other, int prefix) const;
    QString text() const;
    bool operator==(const Ip &) const = default;
};
size_t qHash(const Ip &ip, size_t seed = 0);

// What the kernel says to anybody who asks, over netlink. Nothing here needs a right, and nothing is sent to the network.
namespace Kernel
{
struct Link {
    int index = 0;
    QString name;
    QByteArray kind; // "bridge", "veth", "wireguard", "tun"...; hardware has none
    QByteArray mac;
    bool ether = false; // it has neighbours with addresses of hardware
    bool up = false, loop = false;
    quint64 received = 0, sent = 0;
};
struct Address {
    int link = 0;
    Ip ip;
    int prefix = 0;
};
struct Gateway {
    int link = 0;
    Ip ip;
    quint32 metric = 0;
};
struct Neighbour {
    int link = 0;
    Ip ip;
    QByteArray mac; // six bytes, or it isn't listed
    bool fresh = false; // the kernel is sure of it right now
    bool asking = false; // it is about to find out
};
struct Socket {
    enum Kind { Tcp, Udp };
    Kind kind = Tcp;
    bool listening = false; // TCP that waits, or UDP that isn't tied to one other side
    bool only6 = false;
    Ip own, peer;
    quint16 ownPort = 0, peerPort = 0;
    int link = 0; // tied to one interface
    uint user = 0;
    quint32 inode = 0; // none after its program closed it
    quint64 cookie = 0; // its name for as long as it exists
    qint64 received = -1, sent = -1; // what arrived here and there, as the kernel counts it; -1 is not told
    int delay = -1; // microseconds, there and back
};

QList<Link> links();
QList<Address> addresses();
QList<Gateway> gateways(); // of IPv4, the preferred one first
QList<Neighbour> neighbours(int link = 0);
QList<Neighbour> readNeighbours(const QByteArray &messages); // of a listener
bool sockets(QList<Socket> &out); // false: the kernel didn't answer, or only a part of it

// Tells the last numbers of connections that end.
class Ending
{
public:
    Ending();
    ~Ending();
    Ending(const Ending &) = delete;
    bool works() const { return m_fd >= 0; }
    QList<Socket> take(bool *lost = nullptr);

private:
    int m_fd = -1;
};
}
