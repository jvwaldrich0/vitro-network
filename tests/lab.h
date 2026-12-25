// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// An invented network for the tests: a network namespace of this process alone, without a way out. In it there is either a TAP
// interface whose other side is played by this program (it answers for each device and writes down every packet), or
// a cable to a second namespace where a small server runs. No other interface exists here, so nothing real can be reached.
// Without the right to make one (user namespaces, /dev/net/tun) the tests are skipped and say so.

#include "kernel.h"

#include <QElapsedTimer>
#include <QHash>
#include <QMutex>
#include <QSet>
#include <QTest>
#include <arpa/inet.h>
#include <atomic>
#include <fcntl.h>
#include <functional>
#include <linux/if_tun.h>
#include <linux/rtnetlink.h>
#include <linux/veth.h>
#include <net/if.h>
#include <net/route.h>
#include <poll.h>
#include <csignal>
#include <sched.h>
#include <sys/ioctl.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

namespace Lab
{
inline QByteArray trouble = "Lab::enter() wasn't called";

inline bool put(const char *path, const QByteArray &text)
{
    const int fd = open(path, O_WRONLY | O_CLOEXEC);
    const bool good = fd >= 0 && write(fd, text.constData(), size_t(text.size())) == text.size();
    if (fd >= 0)
        close(fd);
    return good;
}

// Before anything else in main(): a process with threads can't do it.
inline bool enter()
{
    const auto uid = QByteArray::number(geteuid()), gid = QByteArray::number(getegid());
    if (unshare(CLONE_NEWUSER | CLONE_NEWNET) != 0) {
        trouble = "no network of its own could be made here (user namespaces)";
        return false;
    }
    put("/proc/self/setgroups", "deny");
    if (!put("/proc/self/uid_map", uid + ' ' + uid + " 1") || !put("/proc/self/gid_map", gid + ' ' + gid + " 1"))
        qFatal("the namespace isn't usable");
    const auto links = Kernel::links();
    if (links.size() != 1 || !links.constFirst().loop)
        qFatal("this isn't an empty network: %d interfaces", int(links.size()));
    trouble.clear();
    return true;
}

inline bool pings() { return put("/proc/sys/net/ipv4/ping_group_range", QByteArray::number(getegid()) + ' ' + QByteArray::number(getegid())); }

inline sockaddr_in address(const char *ip, int port = 0)
{
    sockaddr_in out{};
    out.sin_family = AF_INET;
    out.sin_port = htons(quint16(port));
    inet_pton(AF_INET, ip, &out.sin_addr);
    return out;
}

inline void set(const char *name, const char *ip, const char *mask, bool up = true)
{
    const int fd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    ifreq ask{};
    qstrncpy(ask.ifr_name, name, IFNAMSIZ);
    if (ip) {
        const auto own = address(ip), range = address(mask);
        memcpy(&ask.ifr_addr, &own, sizeof own);
        if (ioctl(fd, SIOCSIFADDR, &ask) != 0)
            qFatal("no address for %s: %s", name, strerror(errno));
        memcpy(&ask.ifr_netmask, &range, sizeof range);
        ioctl(fd, SIOCSIFNETMASK, &ask);
    }
    ioctl(fd, SIOCGIFFLAGS, &ask);
    ask.ifr_flags = short(up ? ask.ifr_flags | IFF_UP : ask.ifr_flags & ~IFF_UP);
    if (ioctl(fd, SIOCSIFFLAGS, &ask) != 0)
        qFatal("%s doesn't go up: %s", name, strerror(errno));
    close(fd);
}

inline void route(const char *gateway, bool add = true)
{
    const int fd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    rtentry way{};
    const auto all = address("0.0.0.0"), by = address(gateway);
    memcpy(&way.rt_dst, &all, sizeof all);
    memcpy(&way.rt_genmask, &all, sizeof all);
    memcpy(&way.rt_gateway, &by, sizeof by);
    way.rt_flags = RTF_UP | RTF_GATEWAY;
    if (ioctl(fd, add ? SIOCADDRT : SIOCDELRT, &way) != 0 && add)
        qFatal("no way out: %s", strerror(errno));
    close(fd);
}

struct Packet {
    QByteArray from, to; // addresses of hardware
    quint16 kind = 0; // 0x0806 is ARP
    quint32 source = 0, target = 0;
    int protocol = 0, ttl = 0, sourcePort = 0, port = 0, flags = 0;
    QByteArray data;
    qint64 at = 0; // milliseconds
};

struct Device {
    QByteArray mac;
    bool ping = true, there = true;
    QSet<int> open, silent; // ports; the others refuse
    // what it says to a question that comes with UDP; may be anything
    std::function<QByteArray(int port, const QByteArray &question)> say = {};
    std::function<bool()> lose = {}; // this ping gets lost
};

class Net
{
public:
    Net(const char *ip, const char *mask, const char *gateway = nullptr, bool tunnel = false)
        : m_own(ntohl(address(ip).sin_addr.s_addr))
    {
        m_fd = open("/dev/net/tun", O_RDWR | O_CLOEXEC | O_NONBLOCK);
        ifreq ask{};
        qstrncpy(ask.ifr_name, "lab0", IFNAMSIZ);
        ask.ifr_flags = short((tunnel ? IFF_TUN : IFF_TAP) | IFF_NO_PI | IFF_TUN_EXCL);
        if (m_fd < 0 || ioctl(m_fd, TUNSETIFF, &ask) != 0) {
            m_trouble = "no TAP interface can be made here (/dev/net/tun)";
            return;
        }
        put("/proc/sys/net/ipv6/conf/lab0/disable_ipv6", "1"); // or the kernel says hello by itself
        set("lab0", ip, mask);
        if (gateway)
            route(gateway);
        m_clock.start();
        m_thread = std::thread([this] { play(); });
    }
    ~Net()
    {
        m_end = true;
        if (m_thread.joinable())
            m_thread.join();
        if (m_fd >= 0)
            close(m_fd);
    }
    QByteArray trouble() const { return Lab::trouble.isEmpty() ? m_trouble : Lab::trouble; }

    void add(const char *ip, const Device &device)
    {
        const QMutexLocker lock(&m_mutex);
        m_devices.insert(ntohl(address(ip).sin_addr.s_addr), device);
    }
    void remove(const char *ip)
    {
        const QMutexLocker lock(&m_mutex);
        m_devices.remove(ntohl(address(ip).sin_addr.s_addr));
    }
    // It asks this computer for its address, as each device does before it talks to it
    void knock(const char *ip, const QByteArray &mac, const char *whom = nullptr)
    {
        send(QByteArray(6, char(0xff)), mac, 0x0806, arp(1, mac, ntohl(address(ip).sin_addr.s_addr), QByteArray(6, '\0'), whom ? ntohl(address(whom).sin_addr.s_addr) : m_own));
    }
    QList<Packet> packets() const
    {
        const QMutexLocker lock(&m_mutex);
        return m_packets;
    }
    void clear()
    {
        const QMutexLocker lock(&m_mutex);
        m_packets.clear();
    }
    std::function<void(const Packet &)> seen; // set it before anything is sent

private:
    static void add2(QByteArray &out, int value) { out += char(value >> 8), out += char(value); }
    static void add4(QByteArray &out, quint32 value) { add2(out, int(value >> 16)), add2(out, int(value & 0xffff)); }
    static quint16 two(const QByteArray &in, qsizetype at) { return quint16(uchar(in[at]) << 8 | uchar(in[at + 1])); }
    static quint32 four(const QByteArray &in, qsizetype at) { return quint32(two(in, at)) << 16 | two(in, at + 2); }
    static quint16 sum(const QByteArray &of)
    {
        quint32 all = 0;
        for (qsizetype i = 0; i < of.size(); i += 2)
            all += uchar(of[i]) << 8 | (i + 1 < of.size() ? uchar(of[i + 1]) : 0);
        while (all >> 16)
            all = (all & 0xffff) + (all >> 16);
        return quint16(~all);
    }
    static QByteArray arp(int what, const QByteArray &mac, quint32 ip, const QByteArray &toMac, quint32 to)
    {
        QByteArray out = QByteArray::fromHex("0001080006040000");
        out[7] = char(what);
        out += mac;
        add4(out, ip);
        out += toMac;
        add4(out, to);
        return out;
    }
    void send(const QByteArray &to, const QByteArray &from, int kind, const QByteArray &body)
    {
        QByteArray out = to + from;
        add2(out, kind);
        out += body;
        if (write(m_fd, out.constData(), size_t(out.size())) < 0) {} // it is down
    }
    void sendIp(const Packet &answered, const QByteArray &mac, const QByteArray &body)
    {
        QByteArray out = QByteArray::fromHex("4500000000004000400000000000000000000000").first(20);
        out[2] = char((body.size() + 20) >> 8);
        out[3] = char(body.size() + 20);
        out[9] = char(answered.protocol);
        QByteArray places;
        add4(places, answered.target);
        add4(places, answered.source);
        out.replace(12, 8, places);
        const int check = sum(out);
        out[10] = char(check >> 8);
        out[11] = char(check);
        send(answered.from, mac, 0x0800, out + body);
    }
    void play()
    {
        while (!m_end) {
            pollfd wait{m_fd, POLLIN, 0};
            poll(&wait, 1, 50);
            char room[4096];
            for (ssize_t got; (got = read(m_fd, room, sizeof room)) >= 14;)
                hear(QByteArray(room, got));
        }
    }
    void hear(const QByteArray &frame)
    {
        Packet p;
        p.from = frame.sliced(6, 6);
        p.to = frame.first(6);
        p.kind = two(frame, 12);
        p.at = m_clock.elapsed();
        const QByteArray body = frame.sliced(14);
        QByteArray rest;
        if (p.kind == 0x0806 && body.size() >= 28) {
            p.source = four(body, 14);
            p.target = four(body, 24);
            p.flags = two(body, 6);
        } else if (p.kind == 0x0800 && body.size() >= 20) {
            const qsizetype head = 4 * (body[0] & 15);
            p.ttl = uchar(body[8]);
            p.protocol = uchar(body[9]);
            p.source = four(body, 12);
            p.target = four(body, 16);
            rest = body.sliced(head, two(body, 2) - head);
            if (p.protocol != 1) {
                p.sourcePort = two(rest, 0);
                p.port = two(rest, 2);
            }
            if (p.protocol == 6) {
                p.flags = uchar(rest[13]);
                p.data = rest.sliced(4 * (uchar(rest[12]) >> 4));
            } else {
                p.data = rest.sliced(8);
            }
        } else {
            return;
        }
        Device device;
        {
            const QMutexLocker lock(&m_mutex);
            m_packets << p;
            auto it = m_devices.constFind(p.target);
            if (p.kind == 0x0800 && it == m_devices.cend()) // of the router: the rest of the world is behind it
                it = std::find_if(m_devices.cbegin(), m_devices.cend(), [&](const Device &d) { return d.mac == frame.first(6); });
            if (it == m_devices.cend() || !it->there)
                return;
            device = *it;
        }
        if (seen)
            seen(p);
        if (p.kind == 0x0806) {
            if (p.flags == 1)
                send(p.from, device.mac, 0x0806, arp(2, device.mac, p.target, p.from, p.source));
        } else if (p.protocol == 1 && rest[0] == 8 && device.ping && !(device.lose && device.lose())) {
            rest[0] = 0;
            rest[2] = rest[3] = 0;
            const int check = sum(rest);
            rest[2] = char(check >> 8);
            rest[3] = char(check);
            sendIp(p, device.mac, rest);
        } else if (p.protocol == 17 && device.say) {
            const QByteArray words = device.say(p.port, p.data);
            if (words.isNull())
                return;
            QByteArray out;
            add2(out, p.port);
            add2(out, p.sourcePort);
            add2(out, int(words.size() + 8));
            add2(out, 0);
            sendIp(p, device.mac, out + words);
        } else if (p.protocol == 6 && p.flags & 2 && !device.silent.contains(p.port)) {
            QByteArray out;
            add2(out, p.port);
            add2(out, p.sourcePort);
            add4(out, 1000);
            add4(out, four(rest, 4) + 1);
            add2(out, device.open.contains(p.port) ? 0x5012 : 0x5014);
            add2(out, 0xffff);
            add4(out, 0);
            QByteArray all;
            add4(all, p.target);
            add4(all, p.source);
            add2(all, 6);
            add2(all, int(out.size()));
            const int check = sum(all + out);
            out[16] = char(check >> 8);
            out[17] = char(check);
            sendIp(p, device.mac, out);
        }
    }

    quint32 m_own;
    int m_fd = -1;
    QByteArray m_trouble;
    std::thread m_thread;
    std::atomic_bool m_end = false;
    mutable QMutex m_mutex;
    QHash<quint32, Device> m_devices;
    QList<Packet> m_packets;
    QElapsedTimer m_clock;
};

// lab1 here, and its other end as far0 in the network of that process
inline bool cable(pid_t other)
{
    QByteArray out(NLMSG_LENGTH(sizeof(ifinfomsg)), '\0');
    const auto open = [&](quint16 type, const QByteArray &data = {}) {
        const rtattr head{quint16(RTA_LENGTH(data.size())), type};
        const qsizetype at = out.size();
        out += QByteArray(reinterpret_cast<const char *>(&head), sizeof head) + data;
        out.resize(qsizetype(NLMSG_ALIGN(out.size())), '\0');
        return at;
    };
    const auto shut = [&](qsizetype at) { reinterpret_cast<rtattr *>(out.data() + at)->rta_len = quint16(out.size() - at); };
    open(IFLA_IFNAME, QByteArray("lab1", 5));
    const auto info = open(IFLA_LINKINFO);
    open(IFLA_INFO_KIND, QByteArray("veth", 5));
    const auto data = open(IFLA_INFO_DATA), peer = open(VETH_INFO_PEER);
    out += QByteArray(sizeof(ifinfomsg), '\0');
    open(IFLA_IFNAME, QByteArray("far0", 5));
    open(IFLA_NET_NS_PID, QByteArray(reinterpret_cast<const char *>(&other), sizeof other));
    shut(peer), shut(data), shut(info);
    auto *head = reinterpret_cast<nlmsghdr *>(out.data());
    head->nlmsg_len = quint32(out.size());
    head->nlmsg_type = RTM_NEWLINK;
    head->nlmsg_flags = NLM_F_REQUEST | NLM_F_CREATE | NLM_F_EXCL | NLM_F_ACK;
    const int fd = socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC, NETLINK_ROUTE);
    alignas(8) char in[1024];
    const bool good = send(fd, out.constData(), size_t(out.size()), 0) == out.size() && recv(fd, in, sizeof in, 0) >= ssize_t(NLMSG_LENGTH(sizeof(nlmsgerr))) && reinterpret_cast<nlmsghdr *>(in)->nlmsg_type == NLMSG_ERROR && static_cast<nlmsgerr *>(NLMSG_DATA(reinterpret_cast<nlmsghdr *>(in)))->error == 0;
    close(fd);
    return good;
}

// A second computer, at the other end of a cable (veth): 192.168.88.1 on the cable itself and 192.0.2.50 behind it, as if on the
// internet. Its server (port 7000) reads two numbers, takes as many bytes as the first says and sends as many as the second.
// Call it in main(), before there are threads. It ends together with this program.
inline bool second()
{
    if (!trouble.isEmpty())
        return false;
    int ready[2], go[2];
    if (pipe(ready) != 0 || pipe(go) != 0)
        qFatal("no pipe");
    const pid_t child = fork();
    char sign = 0;
    if (child == 0) {
        prctl(PR_SET_PDEATHSIG, SIGKILL);
        if (unshare(CLONE_NEWNET) != 0 || write(ready[1], "1", 1) != 1 || read(go[0], &sign, 1) != 1 || sign != '1')
            _exit(1);
        set("lo", nullptr, nullptr);
        set("far0", "192.168.88.1", "255.255.255.0");
        set("far0:1", "192.0.2.50", "255.255.255.255");
        const int door = socket(AF_INET, SOCK_STREAM, 0);
        auto all = address("0.0.0.0", 7000);
        if (bind(door, reinterpret_cast<sockaddr *>(&all), sizeof all) != 0 || listen(door, 512) != 0 || write(ready[1], "2", 1) != 1)
            _exit(1);
        signal(SIGCHLD, SIG_IGN);
        for (;;) {
            const int one = accept(door, nullptr, nullptr);
            if (one < 0 || fork() != 0) {
                close(one);
                continue;
            }
            static char room[65536];
            quint32 sizes[2];
            while (recv(one, sizes, 8, MSG_WAITALL) == 8) {
                for (quint32 left = ntohl(sizes[0]); left;)
                    if (const ssize_t got = read(one, room, qMin<size_t>(left, sizeof room)); got > 0)
                        left -= quint32(got);
                    else
                        _exit(0);
                for (quint32 left = ntohl(sizes[1]); left;)
                    if (const ssize_t put = write(one, room, qMin<size_t>(left, sizeof room)); put > 0)
                        left -= quint32(put);
                    else
                        _exit(0);
            }
            _exit(0);
        }
    }
    if (child < 0 || read(ready[0], &sign, 1) != 1 || !cable(child)) {
        trouble = "no cable between two networks can be made here (veth)";
        return false;
    }
    set("lo", nullptr, nullptr);
    set("lab1", "192.168.88.10", "255.255.255.0");
    route("192.168.88.1");
    if (write(go[1], "1", 1) != 1 || read(ready[0], &sign, 1) != 1 || sign != '2')
        qFatal("the second computer doesn't work");
    return true;
}

// Sends and takes that many bytes, and waits until the other side has them
inline bool exchange(int fd, quint32 up, quint32 down)
{
    const quint32 sizes[2]{htonl(up), htonl(down)};
    if (send(fd, sizes, 8, MSG_NOSIGNAL) != 8)
        return false;
    static char room[65536];
    while (up)
        if (const ssize_t put = send(fd, room, qMin<size_t>(up, sizeof room), MSG_NOSIGNAL); put > 0)
            up -= quint32(put);
        else
            return false;
    while (down)
        if (const ssize_t got = read(fd, room, qMin<size_t>(down, sizeof room)); got > 0)
            down -= quint32(got);
        else
            return false;
    int left = 1;
    for (int i = 0; i < 200 && (ioctl(fd, TIOCOUTQ, &left) != 0 || left); ++i)
        usleep(5000);
    return left == 0;
}

inline int dial(const char *ip, int port = 7000)
{
    const int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    const auto to = address(ip, port);
    return connect(fd, reinterpret_cast<const sockaddr *>(&to), sizeof to) == 0 ? fd : -1;
}

inline quint32 ip(const char *text) { return ntohl(address(text).sin_addr.s_addr); }
}

// One network at a time; the test ends here when there can't be one
#define LAB_NET(name, ...)                                                                                                                                                                                                                                                     \
    if (!Lab::trouble.isEmpty())                                                                                                                                                                                                                                               \
        QSKIP(Lab::trouble.constData());                                                                                                                                                                                                                                       \
    Lab::Net name(__VA_ARGS__);                                                                                                                                                                                                                                                \
    if (!name.trouble().isEmpty())                                                                                                                                                                                                                                             \
        QSKIP(name.trouble().constData());

namespace Lab
{
// A home of its own in a temporary folder, no system bus, and a systemctl that only writes down what it was told
inline void settle(const QByteArray &home)
{
    for (const char *name : {"HOME", "XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_CACHE_HOME", "XDG_STATE_HOME", "XDG_RUNTIME_DIR"})
        qputenv(name, home);
    qputenv("DBUS_SYSTEM_BUS_ADDRESS", "unix:path=/nonexistent");
    const int fd = open((home + "/systemctl").constData(), O_WRONLY | O_CREAT | O_CLOEXEC, 0700);
    const QByteArray script = "#!/bin/sh\necho \"$@\" >> \"$HOME/told\"\n";
    if (fd < 0 || write(fd, script.constData(), size_t(script.size())) != script.size())
        qFatal("no home for the test");
    close(fd);
    qputenv("PATH", home + ":/usr/bin:/bin");
    if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM"))
        qputenv("QT_QPA_PLATFORM", "offscreen");
}
}

#define LAB_MAIN(Class, App)                                                                                                                                                                                                                                                   \
    int main(int argc, char **argv)                                                                                                                                                                                                                                            \
    {                                                                                                                                                                                                                                                                          \
        Lab::enter();                                                                                                                                                                                                                                                          \
        QTemporaryDir home;                                                                                                                                                                                                                                                    \
        Lab::settle(home.path().toLocal8Bit());                                                     \
        App app(argc, argv);                                                                                                                                                                                                                                                   \
        Class test;                                                                                                                                                                                                                                                            \
        return QTest::qExec(&test, argc, argv);                                                                                                                                                                                                                                \
    }
