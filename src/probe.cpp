// SPDX-License-Identifier: GPL-3.0-or-later
#include "probe.h"
#include "ask.h"
#include "text.h"

#include <QElapsedTimer>
#include <QFile>
#include <QHash>
#include <QRandomGenerator>
#include <QSet>
#include <algorithm>
#include <arpa/inet.h>
#include <cerrno>
#include <cmath>
#include <cstring>
#include <netinet/in.h>
#include <netinet/ip_icmp.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

using namespace Qt::StringLiterals;

namespace
{
constexpr int Pace = 15; // milliseconds between two addresses: a home network takes about ten seconds, and nothing is flooded

struct Fd {
    int fd = -1;
    explicit Fd(int fd = -1) : fd(fd) {}
    Fd(Fd &&other) noexcept : fd(std::exchange(other.fd, -1)) {}
    Fd &operator=(Fd &&other) noexcept
    {
        std::swap(fd, other.fd);
        return *this;
    }
    ~Fd()
    {
        if (fd >= 0)
            close(fd);
    }
    explicit operator bool() const { return fd >= 0; }
};

sockaddr_storage to(const Ip &ip, int port, socklen_t &size)
{
    sockaddr_storage out{};
    if (ip.six) {
        auto *six = reinterpret_cast<sockaddr_in6 *>(&out);
        six->sin6_family = AF_INET6;
        six->sin6_port = htons(quint16(port));
        memcpy(&six->sin6_addr, ip.bytes.data(), 16);
        size = sizeof *six;
    } else {
        auto *four = reinterpret_cast<sockaddr_in *>(&out);
        four->sin_family = AF_INET;
        four->sin_port = htons(quint16(port));
        four->sin_addr.s_addr = htonl(ip.number());
        size = sizeof *four;
    }
    return out;
}

// A socket whose packets can't leave the network. Without all three it isn't used.
Fd near(const Network &network, int type, int protocol)
{
    Fd out(socket(AF_INET, type | SOCK_CLOEXEC | SOCK_NONBLOCK, protocol));
    const int on = 1;
    const QByteArray name = network.interface.toUtf8();
    if (!out || setsockopt(out.fd, SOL_SOCKET, SO_BINDTODEVICE, name.constData(), socklen_t(name.size() + 1)) != 0 || setsockopt(out.fd, SOL_SOCKET, SO_DONTROUTE, &on, sizeof on) != 0 || setsockopt(out.fd, IPPROTO_IP, IP_TTL, &on, sizeof on) != 0)
        return Fd();
    return out;
}

void echo(int fd, const Ip &ip, quint16 number)
{
    struct {
        icmphdr head;
        char body[24];
    } packet{};
    packet.head.type = ICMP_ECHO;
    packet.head.un.echo.sequence = htons(number);
    socklen_t size;
    const auto address = to(ip, 0, size);
    // the first try can bring the complaint about an earlier address
    for (int i = 0; i < 3 && sendto(fd, &packet, sizeof packet, MSG_NOSIGNAL, reinterpret_cast<const sockaddr *>(&address), size) < 0; ++i)
        if (errno == EAGAIN || errno == ENOBUFS)
            usleep(2000);
}

struct Packet {
    Ip ip;
    int port = 0;
    QByteArray data;
};
bool take(int fd, Packet &out)
{
    char room[2048];
    sockaddr_in6 from{};
    for (int i = 0; i < 64; ++i) {
        socklen_t size = sizeof from;
        const ssize_t got = recvfrom(fd, room, sizeof room, 0, reinterpret_cast<sockaddr *>(&from), &size);
        if (got < 0 && errno != EAGAIN)
            continue; // a complaint that belongs to something sent before
        if (got < 0)
            return false;
        const bool six = from.sin6_family == AF_INET6;
        out.ip = six ? Ip::read(&from.sin6_addr, true) : Ip::read(&reinterpret_cast<sockaddr_in *>(&from)->sin_addr, false);
        out.port = ntohs(from.sin6_port); // at the same place in both
        out.data = QByteArray(room, got);
        return true;
    }
    return false;
}

void wait(std::initializer_list<int> fds, int ms)
{
    pollfd list[8];
    nfds_t count = 0;
    for (const int fd : fds)
        if (fd >= 0)
            list[count++] = {fd, POLLIN, 0};
    poll(list, count, qMax(0, ms));
}

QList<Ip> servers(const QString &resolver)
{
    QList<Ip> out;
    QFile file(resolver);
    if (file.open(QIODevice::ReadOnly))
        for (const QByteArray &line : file.readAll().split('\n'))
            if (const auto parts = line.simplified().split(' '); parts.size() >= 2 && parts[0] == "nameserver")
                if (const Ip ip = Ip::parse(QString::fromLatin1(parts[1])); !ip.any() && out.size() < 3)
                    out << ip;
    return out;
}

// One question to a server of names; -1 when it doesn't answer, or how long it took
double lookUp(const Ip &server, const QByteArrayList &name, quint16 type, int patience, const Probe::Stop *stop, std::optional<Ask::Answer> *out = nullptr)
{
    Fd fd(socket(server.six ? AF_INET6 : AF_INET, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0));
    socklen_t size;
    const auto address = to(server, 53, size);
    const quint16 id = quint16(QRandomGenerator::system()->generate());
    const QByteArray question = Ask::dns(id, name, type, true);
    // tied to the server: the kernel lets nobody else answer
    if (!fd || connect(fd.fd, reinterpret_cast<const sockaddr *>(&address), size) != 0)
        return -1;
    QElapsedTimer clock;
    clock.start();
    if (send(fd.fd, question.constData(), size_t(question.size()), MSG_NOSIGNAL) < 0)
        return -1;
    while (clock.elapsed() < patience && !(stop && *stop)) {
        wait({fd.fd}, int(qMin<qint64>(100, patience - clock.elapsed())));
        char room[2048];
        const ssize_t got = recv(fd.fd, room, sizeof room, 0);
        if (got < 0 && errno != EAGAIN)
            return -1; // refused
        if (got > 0)
            if (const auto answer = Ask::answer(QByteArray(room, got), id, name, type)) {
                if (out)
                    *out = answer;
                return double(clock.nsecsElapsed()) / 1e6;
            }
    }
    return -1;
}

void names(const Network &network, QList<Probe::Device> &devices, const Probe::Stop &stop, const std::function<void(double)> &step)
{
    Fd socket = near(network, SOCK_DGRAM, 0);
    if (!socket)
        return;
    QHash<Ip, Probe::Device *> by;
    for (auto &device : devices)
        by.insert(device.ips.constFirst(), &device);
    const quint16 base = quint16(QRandomGenerator::system()->generate());
    const auto id = [&](const Ip &ip) { return quint16(base + ip.number()); };
    const auto rank = [](const QString &from) { return from == u"mdns"_s ? 3 : from == u"router"_s ? 2 : from == u"windows"_s ? 1 : 0; };
    const auto name = [&](Probe::Device *device, const QByteArray &as, const QString &from) {
        if (!as.trimmed().isEmpty() && rank(from) > rank(device->from)) {
            device->host = Text::name(as, 63);
            device->from = from;
        }
    };
    const auto read = [&](int ms) {
        QElapsedTimer clock;
        clock.start();
        do {
            wait({socket.fd}, int(ms - clock.elapsed()));
            for (Packet packet; take(socket.fd, packet);) {
                if (packet.port == 53 && packet.ip == network.gateway) {
                    for (auto it = by.cbegin(); packet.data.size() > 2 && it != by.cend(); ++it)
                        if (uchar(packet.data[0]) << 8 == (id(it.key()) & 0xff00) && uchar(packet.data[1]) == (id(it.key()) & 0xff))
                            if (const auto answer = Ask::answer(packet.data, id(it.key()), Ask::backwards(it.key()), 12); answer && !answer->name.isEmpty())
                                name(it.value(), answer->name.constFirst(), u"router"_s);
                    continue;
                }
                Probe::Device *device = by.value(packet.ip); // each one speaks only for itself
                if (!device)
                    continue;
                if (packet.port == 5353) {
                    if (const auto answer = Ask::answer(packet.data, id(packet.ip), Ask::backwards(packet.ip), 12); answer && !answer->name.isEmpty())
                        name(device, answer->name.constFirst(), u"mdns"_s);
                } else if (packet.port == 137) {
                    if (const auto answer = Ask::windowsName(packet.data, id(packet.ip)))
                        name(device, *answer, u"windows"_s);
                }
            }
        } while (clock.elapsed() < ms && !stop);
    };
    for (const int round : {0, 1}) {
        int done = 0;
        for (auto &device : devices) {
            const Ip ip = device.ips.constFirst();
            if (stop)
                return;
            if (device.host.isEmpty()) {
                const auto send = [&](const Ip &whom, int port, const QByteArray &question) {
                    socklen_t size;
                    const auto address = to(whom, port, size);
                    for (int i = 0; i < 3 && sendto(socket.fd, question.constData(), size_t(question.size()), MSG_NOSIGNAL, reinterpret_cast<const sockaddr *>(&address), size) < 0; ++i) {}
                };
                send(ip, 5353, Ask::dns(id(ip), Ask::backwards(ip), 12, false));
                send(ip, 137, Ask::windows(id(ip)));
                if (!network.gateway.any())
                    send(network.gateway, 53, Ask::dns(id(ip), Ask::backwards(ip), 12, true));
                read(Pace);
            }
            if (step)
                step(0.85 + 0.15 * (round + double(++done) / devices.size()) / 2);
        }
        read(700);
    }
}
}

Probe::Found Probe::devices(const Network &network, const Stop &stop, const std::function<void(double)> &step)
{
    Found out;
    out.trouble = network.refused();
    if (!out.trouble.isEmpty())
        return out;
    // without the right to ping, any packet makes the kernel ask who has the address
    Fd ping = near(network, SOCK_DGRAM, IPPROTO_ICMP);
    const bool pings = bool(ping);
    if (!pings)
        ping = near(network, SOCK_DGRAM, 0);
    if (!ping) {
        out.trouble = u"denied"_s;
        return out;
    }
    QList<Ip> all;
    for (quint32 n = network.first(); n <= network.last(); ++n)
        if (const Ip ip = Ip::v4(n); network.holds(ip))
            all << ip;
    out.asked = int(all.size());

    struct Seen {
        double delay = -1;
        QByteArray mac;
    };
    QHash<Ip, Seen> seen;
    QHash<int, std::pair<Ip, qint64>> sent; // by number
    QElapsedTimer clock;
    clock.start();
    qint64 looked = 0;
    int number = 0;
    const auto listen = [&](int ms) { // false: stop
        const qint64 until = clock.elapsed() + ms;
        do {
            wait({ping.fd}, int(until - clock.elapsed()));
            for (Packet packet; take(ping.fd, packet);) {
                if (!pings || packet.data.size() < 8 || packet.data[0] != ICMP_ECHOREPLY)
                    continue;
                const auto which = sent.constFind(uchar(packet.data[6]) << 8 | uchar(packet.data[7]));
                if (which == sent.cend() || !(which->first == packet.ip))
                    continue;
                Seen &one = seen[packet.ip];
                const double delay = double(clock.nsecsElapsed() - which->second) / 1e6;
                one.delay = one.delay < 0 ? delay : qMin(one.delay, delay);
            }
            if (clock.elapsed() - looked > 400) {
                looked = clock.elapsed();
                if (!network.still()) {
                    out.trouble = u"moved"_s;
                    return false;
                }
                for (const auto &neighbour : Kernel::neighbours(network.link))
                    if (network.holds(neighbour.ip) && (neighbour.fresh || seen.contains(neighbour.ip))) // sure of it in the last half minute, or it answered
                        seen[neighbour.ip].mac = neighbour.mac;
            }
            if (stop) {
                out.trouble = u"stopped"_s;
                return false;
            }
        } while (clock.elapsed() < until);
        return true;
    };
    const auto ask = [&](const Ip &ip) {
        ++number;
        sent.insert(number, {ip, clock.nsecsElapsed()});
        if (pings)
            return echo(ping.fd, ip, quint16(number));
        socklen_t size;
        const auto address = to(ip, 9, size); // "discard"
        for (int i = 0; i < 3 && sendto(ping.fd, "", 0, MSG_NOSIGNAL, reinterpret_cast<const sockaddr *>(&address), size) < 0; ++i) {}
    };
    if (!network.still()) {
        out.trouble = u"moved"_s;
        return out;
    }
    bool go = true;
    for (const int round : {0, 1}) { // phones that sleep miss the first one
        int done = 0;
        for (const Ip &ip : std::as_const(all)) {
            ++done;
            if (const auto known = seen.constFind(ip); known != seen.cend() && !known->mac.isEmpty() && (known->delay >= 0 || !pings))
                continue;
            ask(ip);
            if (!(go = listen(Pace)))
                break;
            if (step)
                step(0.75 * (round + double(done) / all.size()) / 2);
        }
        if (!go || !(go = listen(1300)))
            break;
    }
    // what was known before is asked again by the kernel only after five seconds
    for (int i = 0; go && i < 16; ++i) {
        const auto list = Kernel::neighbours(network.link);
        if (std::ranges::none_of(list, [&](const auto &n) { return n.asking && network.holds(n.ip) && !seen.contains(n.ip); }))
            break;
        go = listen(600);
        if (step)
            step(0.75 + 0.1 * i / 16);
    }
    if (out.trouble == u"moved"_s) // nothing of it is of one network
        return out;
    QHash<QByteArray, int> places;
    QList<Ip> order;
    for (auto it = seen.cbegin(); it != seen.cend(); ++it)
        if (!it->mac.isEmpty())
            order << it.key();
    std::ranges::sort(order, {}, &Ip::number);
    for (const Ip &ip : std::as_const(order)) {
        const Seen &one = *seen.constFind(ip);
        if (const auto place = places.constFind(one.mac); place != places.cend()) { // one device with several addresses
            out.devices[*place].ips << ip;
            continue;
        }
        places.insert(one.mac, int(out.devices.size()));
        out.devices << Device{one.mac, {ip}, one.delay, {}, {}};
    }
    for (const auto &neighbour : Kernel::neighbours(network.link))
        if (const auto place = places.constFind(neighbour.mac); neighbour.ip.six && place != places.cend() && out.devices[*place].ips.size() < 8)
            out.devices[*place].ips << neighbour.ip;
    if (go)
        names(network, out.devices, stop, step);
    if (stop)
        out.trouble = u"stopped"_s;
    return out;
}

const QList<int> &Probe::usual()
{
    static const QList<int> all{21, 22, 23, 25, 53, 80, 81, 88, 110, 111, 135, 139, 143, 443, 445, 465, 515, 548, 554, 587, 631, 873, 993, 995, 1080, 1400, 1433, 1883, 1900, 2049, 2375, 3000, 3306, 3389, 3689, 5000, 5001, 5060, 5201, 5357, 5432, 5555, 5900, 6379, 6443, 7000, 7100, 8000, 8008, 8009, 8060, 8080, 8081, 8096, 8123, 8443, 8883, 8888, 9000, 9090, 9100, 9443, 10000, 11434, 27017, 32400, 49152, 62078};
    return all;
}

Probe::Ports Probe::ports(const Network &network, const QByteArray &mac, const Ip &ip, const Stop &stop, const std::function<void(double)> &step)
{
    Ports out;
    out.trouble = network.refused();
    if (out.trouble.isEmpty() && (!network.holds(ip) || mac.size() != 6))
        out.trouble = u"gone"_s;
    if (!out.trouble.isEmpty())
        return out;
    // is it still the same device?
    {
        Fd ping = near(network, SOCK_DGRAM, IPPROTO_ICMP);
        if (!ping)
            ping = near(network, SOCK_DGRAM, 0);
        if (!ping) {
            out.trouble = u"denied"_s;
            return out;
        }
        socklen_t size;
        const auto address = to(ip, 9, size);
        bool same = false;
        for (int i = 0; i < 40 && !same && !stop; ++i) {
            if (i % 15 == 0) {
                echo(ping.fd, ip, quint16(i + 1));
                sendto(ping.fd, "", 0, MSG_NOSIGNAL, reinterpret_cast<const sockaddr *>(&address), size);
            }
            usleep(50'000);
            for (const auto &neighbour : Kernel::neighbours(network.link))
                if (neighbour.ip == ip) {
                    if (neighbour.mac != mac) {
                        out.trouble = u"gone"_s;
                        return out;
                    }
                    same = true;
                }
        }
        if (!same || !network.still()) {
            out.trouble = stop ? u"stopped"_s : same ? u"moved"_s : u"gone"_s;
            return out;
        }
    }
    struct Trial {
        Fd fd;
        int number;
        qint64 since;
    };
    std::vector<Trial> trials;
    QList<int> left = usual();
    QElapsedTimer clock;
    clock.start();
    qint64 looked = 0;
    while (!left.isEmpty() || !trials.empty()) {
        if (stop) {
            out.trouble = u"stopped"_s;
            break;
        }
        if (clock.elapsed() - looked > 500) {
            looked = clock.elapsed();
            if (!network.still()) {
                out.trouble = u"moved"_s;
                break;
            }
        }
        if (!left.isEmpty() && trials.size() < 8) {
            const int number = left.takeFirst();
            Fd fd = near(network, SOCK_STREAM, 0);
            if (!fd) {
                out.trouble = u"denied"_s;
                break;
            }
            const int once = 2;
            setsockopt(fd.fd, IPPROTO_TCP, TCP_SYNCNT, &once, sizeof once);
            socklen_t size;
            const auto address = to(ip, number, size);
            if (connect(fd.fd, reinterpret_cast<const sockaddr *>(&address), size) == 0)
                out.ports << Port{number, Port::Open};
            else if (errno == EINPROGRESS)
                trials.push_back({std::move(fd), number, clock.elapsed()});
            else
                out.ports << Port{number, errno == ECONNREFUSED ? Port::Closed : Port::Silent};
        }
        std::vector<pollfd> list;
        for (const auto &trial : trials)
            list.push_back({trial.fd.fd, POLLOUT, 0});
        poll(list.data(), list.size(), Pace);
        for (size_t i = trials.size(); i-- > 0;) {
            int error = 0;
            socklen_t size = sizeof error;
            if (list[i].revents) {
                getsockopt(trials[i].fd.fd, SOL_SOCKET, SO_ERROR, &error, &size);
                out.ports << Port{trials[i].number, !error ? Port::Open : error == ECONNREFUSED ? Port::Closed : Port::Silent};
            } else if (clock.elapsed() - trials[i].since > 1500)
                out.ports << Port{trials[i].number, Port::Silent};
            else
                continue;
            trials.erase(trials.begin() + long(i)); // closed without a word
        }
        if (step)
            step(double(out.ports.size()) / double(usual().size()));
    }
    std::ranges::sort(out.ports, {}, &Port::number);
    return out;
}

static double middle(QList<double> all)
{
    if (all.isEmpty())
        return -1;
    std::ranges::sort(all);
    return all.size() % 2 ? all[all.size() / 2] : (all[all.size() / 2] + all[all.size() / 2 - 1]) / 2;
}

Probe::Quality Probe::quality(const Stop &stop, const std::function<void(double)> &step, const Around &around)
{
    Quality out;
    const auto gateways = Kernel::gateways();
    const auto way = std::ranges::find_if(gateways, [](const auto &g) { return !g.ip.any(); });
    if (gateways.isEmpty()) {
        out.trouble = u"offline"_s;
        return out;
    }
    if (way != gateways.cend())
        out.gateway.ip = way->ip;
    out.world.ip = around.world;
    Fd ping(socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, IPPROTO_ICMP));
    if (!ping) {
        out.trouble = u"denied"_s;
        return out;
    }
    Pings *both[]{&out.gateway, &out.world};
    QList<double> times[2];
    QHash<int, qint64> sent;
    QSet<int> came;
    QElapsedTimer clock;
    clock.start();
    const auto listen = [&](int ms) {
        const qint64 until = clock.elapsed() + ms;
        do {
            wait({ping.fd}, int(qMin<qint64>(100, until - clock.elapsed())));
            for (Packet packet; take(ping.fd, packet);) {
                const qint64 now = clock.nsecsElapsed();
                if (packet.data.size() < 8 || packet.data[0] != ICMP_ECHOREPLY)
                    continue;
                const int number = uchar(packet.data[6]) << 8 | uchar(packet.data[7]);
                if (!sent.contains(number) || came.contains(number) || !(packet.ip == both[number % 2]->ip)) // twice is once
                    continue;
                came.insert(number);
                times[number % 2] << double(now - sent[number]) / 1e6;
            }
        } while (clock.elapsed() < until && !stop);
    };
    for (int i = 0; i < around.count && !stop; ++i) {
        for (const int which : {0, 1})
            if (!both[which]->ip.any()) {
                const int number = 2 * (i + 1) + which;
                sent.insert(number, clock.nsecsElapsed());
                echo(ping.fd, both[which]->ip, quint16(number));
                ++both[which]->sent;
            }
        listen(200);
        if (step)
            step(0.8 * (i + 1) / around.count);
    }
    if (!stop && came.size() < sent.size())
        listen(1000);
    for (const int which : {0, 1}) {
        Pings &of = *both[which];
        const auto &list = times[which];
        of.came = int(list.size());
        if (list.isEmpty())
            continue;
        of.least = std::ranges::min(list);
        of.most = std::ranges::max(list);
        of.middle = middle(list);
        double moves = 0;
        for (qsizetype i = 1; i < list.size(); ++i)
            moves += std::abs(list[i] - list[i - 1]);
        of.jitter = list.size() > 1 ? moves / double(list.size() - 1) : 0;
    }
    if (const auto all = servers(around.resolver); !all.isEmpty()) {
        out.server = all.constFirst();
        QList<double> list;
        for (int i = 0; i < 5 && !stop; ++i) {
            const double took = lookUp(out.server, QByteArray(WorldName).split('.'), 1, 1500, &stop);
            ++out.asked;
            if (took >= 0) {
                if (list.isEmpty())
                    out.firstName = took;
                list << took;
            }
            if (step)
                step(0.8 + 0.04 * (i + 1));
            if (out.asked == 2 && list.isEmpty()) // it won't
                break;
        }
        out.answered = int(list.size());
        out.name = middle(list);
    }
    if (stop)
        out.trouble = u"stopped"_s;
    return out;
}

QString Probe::nameOf(const Ip &ip, QString *trouble, const QString &resolver)
{
    const auto all = servers(resolver);
    for (const Ip &server : all) {
        std::optional<Ask::Answer> answer;
        if (lookUp(server, Ask::backwards(ip), 12, 3000, nullptr, &answer) < 0 || !answer)
            continue;
        return answer->name.isEmpty() ? QString() : Text::name(answer->name.join('.'), 253);
    }
    if (trouble)
        *trouble = u"silent"_s;
    return {};
}
