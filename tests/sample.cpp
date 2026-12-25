// SPDX-License-Identifier: GPL-3.0-or-later

// An invented computer in an invented home, for pictures: the same functions as in kernel.cpp, programs.cpp and probe.cpp.
// Nothing here is read of the real computer, and nothing is sent. The addresses on the internet are those kept for documentation.
#include "ask.h"
#include "kernel.h"
#include "probe.h"
#include "programs.h"

#include <QElapsedTimer>
#include <QThread>
#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;

namespace
{
double seconds()
{
    static const QElapsedTimer clock = [] { QElapsedTimer c; c.start(); return c; }();
    return double(clock.elapsed()) / 1000 + 400;
}

struct App {
    const char *key, *name, *icon, *process;
    int pid;
};
const App apps[]{
    {"app:firefox", "Firefox", "firefox", "firefox", 2210},
    {"app:steam", "Steam", "steam", "steam", 3120},
    {"app:org.kde.kmail2", "KMail", "kmail", "kmail", 2350},
    {"app:com.obsproject.Studio", "OBS Studio", "com.obsproject.Studio", "obs", 4980},
    {"app:org.kde.kdeconnect", "KDE Connect", "kdeconnect", "kdeconnectd", 1420},
    {"run:rsync", "rsync", "", "rsync", 5210},
    {"run:python3", "python3", "", "python3", 6110},
    {"app:org.kde.neochat", "NeoChat", "org.kde.neochat", "neochat", 2600},
};
enum { Firefox, Steam, Mail, Studio, Connect, Rsync, Python, Chat, Root };

struct Line {
    int app;
    const char *ip;
    int port;
    double down, up; // bytes in a second
    int delay; // microseconds
    bool udp = false;
};
const Line lines[]{
    {Steam, "203.0.113.41", 443, 5.9e6, 9e4, 11200}, {Steam, "203.0.113.42", 443, 4.1e6, 6e4, 11900}, {Steam, "198.51.100.12", 27018, 220, 180, 32100},
    {Firefox, "198.51.100.77", 443, 8.4e5, 2.2e4, 14800}, {Firefox, "198.51.100.78", 443, 1.6e5, 9e3, 15100}, {Firefox, "192.0.2.80", 443, 2.4e4, 3e3, 21000}, {Firefox, "192.0.2.81", 443, 0, 0, 22500}, {Firefox, "203.0.113.90", 443, 3e3, 900, 48000}, {Firefox, "2001:db8:10::21", 443, 5.2e4, 4e3, 13300}, {Firefox, "2001:db8:10::22", 443, 0, 0, -1, true},
    {Studio, "192.0.2.15", 443, 4e3, 7.4e5, 24100}, {Studio, "192.0.2.15", 443, 900, 2.1e5, 24600},
    {Mail, "198.51.100.25", 993, 300, 90, 28000}, {Mail, "198.51.100.25", 993, 0, 0, 28400},
    {Chat, "203.0.113.150", 443, 1.8e3, 700, 39000},
    {Rsync, "192.168.77.30", 22, 2.4e4, 1.35e6, 900},
    {Connect, "192.168.77.42", 1716, 60, 40, 5200},
    {Root, "192.0.2.123", 443, 0, 0, 30000},
};
struct Open {
    int app;
    const char *ip;
    int port;
    bool udp;
};
const Open doors[]{{Root, "0.0.0.0", 22, false}, {Root, "::", 22, false}, {Connect, "::", 1716, false}, {Connect, "::", 1716, true}, {Steam, "0.0.0.0", 27036, false}, {Python, "0.0.0.0", 8000, false}, {Root, "0.0.0.0", 5353, true}, {Root, "127.0.0.1", 631, false}, {Root, "::1", 631, false}, {Steam, "127.0.0.1", 27060, false}, {Root, "192.168.122.1", 53, false}, {Root, "192.168.122.1", 53, true}, {Firefox, "0.0.0.0", 41822, true}};

// a slow wave, so that it lives; the whole of it never goes back
double wave(double t, int number) { return t + 2 * std::sin(t / 7 + number) + 0.5 * std::sin(t / 2.3 + number * 2); }

QByteArray hex(const char *text) { return QByteArray::fromHex(text); }
struct Thing {
    const char *mac, *ip, *host;
    double delay;
    QList<int> open;
    const char *six = nullptr;
};
const QList<Thing> things{{"9c3dcf4a1001", "192.168.77.1", "router", 1.4, {53, 80, 443}, "fe80::9e3d:cfff:fe4a:1001"}, {"001132a51c30", "192.168.77.30", "attic-nas", 0.8, {22, 80, 139, 443, 445, 5000, 5001, 32400}}, {"b827eb7d2215", "192.168.77.31", "pi-garden", 2.6, {22, 8123}}, {"5caafd100142", "192.168.77.35", "Sonos-Kitchen", 6.1, {1400, 1443}}, {"3c2af4112233", "192.168.77.36", "printer", 9.8, {80, 443, 515, 631, 9100}}, {"da64bc77e142", "192.168.77.42", "Anas-Phone", 48, {}}, {"8c79f5a0b044", "192.168.77.44", "Living-Room-TV", 12, {7000, 8008, 8009, 8080}}, {"ecfabc55e750", "192.168.77.50", "", 31, {80}}, {"8e10aa310b57", "192.168.77.57", "", -1, {}}};
}

QList<Kernel::Link> Kernel::links()
{
    const double t = seconds();
    double down = 0, up = 0;
    int number = 1;
    for (const auto &line : lines) {
        down += line.down * wave(t, number);
        up += line.up * wave(t, number++);
    }
    return {{.index = 1, .name = u"lo"_s, .up = true, .loop = true}, {.index = 2, .name = u"wlan0"_s, .mac = hex("8cb87ea1b2c3"), .ether = true, .up = true, .received = quint64(down * 1.04 + 3e4 * t), .sent = quint64(up * 1.05 + 1e4 * t)}, {.index = 3, .name = u"virbr0"_s, .kind = "bridge", .ether = true, .up = true}};
}
QList<Kernel::Address> Kernel::addresses() { return {{1, Ip::parse(u"127.0.0.1"_s), 8}, {2, Ip::parse(u"192.168.77.24"_s), 24}, {3, Ip::parse(u"192.168.122.1"_s), 24}}; }
QList<Kernel::Gateway> Kernel::gateways() { return {{2, Ip::parse(u"192.168.77.1"_s), 600}}; }
QList<Kernel::Neighbour> Kernel::neighbours(int) { return {{2, Ip::parse(u"192.168.77.1"_s), hex(things[0].mac), true, false}}; }
QList<Kernel::Neighbour> Kernel::readNeighbours(const QByteArray &) { return {}; }

bool Kernel::sockets(QList<Socket> &out)
{
    const double t = seconds();
    quint32 number = 1;
    for (const auto &line : lines) {
        const Ip peer = Ip::parse(QString::fromLatin1(line.ip));
        const double way = wave(t, int(number));
        out << Socket{.kind = line.udp ? Socket::Udp : Socket::Tcp, .own = Ip::parse(peer.six ? u"2001:db8:77::24"_s : u"192.168.77.24"_s), .peer = peer, .ownPort = quint16(40000 + number * 7), .peerPort = quint16(line.port), .user = line.app == Root ? 0u : 1000u, .inode = number * 16 + quint32(line.app), .cookie = number, .received = line.udp ? -1 : qint64(line.down * way), .sent = line.udp ? -1 : qint64(line.up * way), .delay = line.delay};
        ++number;
    }
    for (const auto &door : doors) {
        out << Socket{.kind = door.udp ? Socket::Udp : Socket::Tcp, .listening = true, .own = Ip::parse(QString::fromLatin1(door.ip)), .ownPort = quint16(door.port), .user = door.app == Root ? 0u : 1000u, .inode = number * 16 + quint32(door.app), .cookie = number};
        ++number;
    }
    return true;
}
Kernel::Ending::Ending() : m_fd(0) {}
Kernel::Ending::~Ending() = default;
QList<Kernel::Socket> Kernel::Ending::take(bool *) { return {}; }

void Programs::look(const QSet<quint32> &) {}
Owner Programs::gone() { return {.key = u"gone:"_s, .name = {}, .icon = {}, .process = {}}; }
Owner Programs::read(int) { return gone(); }
Owner Programs::user(uint) { return {.key = u"user:root"_s, .name = u"root"_s, .icon = {}, .process = {}}; }
const Owner *Programs::of(quint32 inode) const
{
    static const QList<Owner> all = [] {
        QList<Owner> out;
        for (const App &app : apps)
            out << Owner{QString::fromLatin1(app.key), QString::fromLatin1(app.name), QString::fromLatin1(app.icon), QString::fromLatin1(app.process), app.pid};
        return out;
    }();
    return inode % 16 == Root ? nullptr : &all[inode % 16];
}

Probe::Found Probe::devices(const Network &network, const Stop &stop, const std::function<void(double)> &step)
{
    for (int i = 0; i < 40 && !stop; ++i, QThread::msleep(25))
        if (step)
            step(i / 40.0);
    Found out;
    out.asked = int(network.last() - network.first());
    for (const auto &thing : things) {
        Device device{hex(thing.mac), {Ip::parse(QString::fromLatin1(thing.ip))}, thing.delay, QString::fromLatin1(thing.host), u"mdns"_s};
        if (thing.six)
            device.ips << Ip::parse(QString::fromLatin1(thing.six));
        out.devices << device;
    }
    return out;
}

const QList<int> &Probe::usual()
{
    static const QList<int> all = [] {
        QList<int> out;
        for (const auto &thing : things)
            for (const int port : thing.open)
                if (!out.contains(port))
                    out << port;
        for (int port = 1; out.size() < 68; port += 113)
            out << port;
        return out;
    }();
    return all;
}

Probe::Ports Probe::ports(const Network &, const QByteArray &mac, const Ip &, const Stop &stop, const std::function<void(double)> &step)
{
    for (int i = 0; i < 20 && !stop; ++i, QThread::msleep(25))
        if (step)
            step(i / 20.0);
    Ports out;
    const auto thing = std::ranges::find_if(things, [&](const Thing &t) { return hex(t.mac) == mac; });
    for (const int port : usual())
        out.ports << Port{port, thing != things.cend() && thing->open.contains(port) ? Port::Open : Port::Closed};
    std::ranges::sort(out.ports, {}, &Port::number);
    return out;
}

Probe::Quality Probe::quality(const Stop &stop, const std::function<void(double)> &step, const Around &)
{
    for (int i = 0; i < 40 && !stop; ++i, QThread::msleep(25))
        if (step)
            step(i / 40.0);
    const Ip router = Ip::parse(u"192.168.77.1"_s);
    return {{}, {router, 20, 20, 1.1, 1.6, 4.2, 0.4}, {Ip::parse(u"1.1.1.1"_s), 20, 20, 9.8, 11.3, 19.6, 1.2}, router, 5, 5, 13.4, 1.8};
}

QString Probe::nameOf(const Ip &ip, QString *, const QString &)
{
    QThread::msleep(200);
    return ip.six ? QString() : u"edge-%1.example.net"_s.arg(ip.bytes[3]);
}
