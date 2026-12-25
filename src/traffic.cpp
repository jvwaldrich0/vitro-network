// SPDX-License-Identifier: GPL-3.0-or-later
#include "traffic.h"

#include <QFile>
#include <algorithm>
#include <arpa/inet.h>
#include <limits>
#include <netdb.h>
#include <unistd.h>

using namespace Qt::StringLiterals;

Traffic::Traffic()
{
    if (QFile file(u"/proc/sys/net/ipv4/ip_local_port_range"_s); file.open(QIODevice::ReadOnly)) {
        const auto parts = file.readAll().simplified().split(' ');
        if (parts.size() == 2) {
            m_firstTemporary = parts[0].toInt();
            m_lastTemporary = parts[1].toInt();
        }
    }
}

QString Traffic::service(int port, bool udp)
{
    static QHash<int, QString> known; // /etc/services is read from the start each time
    const int key = udp ? port + 65536 : port;
    if (const auto it = known.constFind(key); it != known.cend())
        return *it;
    const servent *entry = getservbyport(htons(quint16(port)), udp ? "udp" : "tcp");
    return *known.insert(key, entry ? QString::fromLatin1(entry->s_name) : QString());
}

Traffic::Where Traffic::where(const Ip &ip, const QList<Kernel::Link> &links, const QList<Kernel::Address> &addresses)
{
    if (ip.loopback())
        return Self;
    for (const auto &address : addresses)
        if (address.ip == ip)
            return Self;
    for (const auto &address : addresses)
        if (!ip.linkLocal() && ip.within(address.ip, address.prefix)) {
            const auto link = std::ranges::find(links, address.link, &Kernel::Link::index);
            if (link != links.cend() && (link->kind == "bridge" || link->kind == "veth"))
                return Inside;
        }
    if (ip.linkLocal())
        return Private;
    if (ip.six)
        return (ip.bytes[0] & 0xfe) == 0xfc ? Private : Internet;
    const quint32 n = ip.number();
    return n >> 24 == 10 || n >> 20 == 0xac1 || n >> 16 == 0xc0a8 || n >> 22 == 0x191 ? Private : Internet;
}

void Traffic::push(QList<qreal> &list, qreal value) const
{
    if (list.size() >= Span)
        list.removeFirst();
    list.append(value);
}

Traffic::Program &Traffic::program(const Owner &owner)
{
    auto it = m_all.find(owner.key);
    if (it == m_all.end())
        it = m_all.insert(owner.key, {.owner = owner});
    return *it;
}

void Traffic::count(Flow &flow, const Kernel::Socket &now, double seconds)
{
    const bool in = flow.where <= Inside;
    if (now.received < 0)
        return;
    const qint64 down = qMax<qint64>(0, now.received - qMax<qint64>(0, flow.socket.received)), up = qMax<qint64>(0, now.sent - qMax<qint64>(0, flow.socket.sent));
    flow.socket.received = now.received;
    flow.socket.sent = now.sent;
    flow.countedDown += down;
    flow.countedUp += up;
    flow.down = seconds > 0 ? down / seconds : 0;
    flow.up = seconds > 0 ? up / seconds : 0;
    Program &of = m_all[flow.program];
    of.totalDown[in] += down;
    of.totalUp[in] += up;
    of.down[in] += flow.down;
    of.up[in] += flow.up;
}

void Traffic::rest()
{
    m_last = -1;
}

void Traffic::read(qint64 now)
{
    const double seconds = m_last < 0 ? 0 : (now - m_last) / 1000.0;
    m_last = now;
    ++m_round;
    m_links = Kernel::links();
    if (const auto addresses = Kernel::addresses(); m_where.size() > 20000 || addresses.size() != m_addresses.size() || !std::ranges::equal(addresses, m_addresses, {}, &Kernel::Address::ip, &Kernel::Address::ip)) {
        m_addresses = addresses;
        m_where.clear();
    }

    // the whole of it, as the hardware counts it: with UDP, headers and what is of the system
    m_down = m_up = 0;
    QHash<int, std::pair<quint64, quint64>> bytes;
    for (const auto &link : std::as_const(m_links)) {
        if (link.loop || !link.kind.isEmpty())
            continue;
        bytes.insert(link.index, {link.received, link.sent});
        if (const auto before = m_bytes.constFind(link.index); before != m_bytes.cend() && link.received >= before->first && link.sent >= before->second) {
            const quint64 down = link.received - before->first, up = link.sent - before->second;
            m_totalDown += down;
            m_totalUp += up;
            m_down += seconds > 0 ? down / seconds : 0;
            m_up += seconds > 0 ? up / seconds : 0;
        }
    }
    m_bytes = bytes;

    for (auto &one : m_all)
        for (const int in : {0, 1})
            one.down[in] = one.up[in] = one.flows[in] = one.untold[in] = 0;

    // what ended is read before what is there, so that nothing is counted twice
    bool lost = false;
    const QList<Kernel::Socket> ended = m_ending.works() ? m_ending.take(&lost) : QList<Kernel::Socket>();
    QList<Kernel::Socket> sockets;
    m_missed |= lost;
    m_whole = Kernel::sockets(sockets);

    const uint own = geteuid();
    QSet<quint32> inodes;
    for (const auto &socket : std::as_const(sockets))
        if (socket.inode && socket.user == own)
            inodes.insert(socket.inode);
    m_programs.look(inodes);

    const auto place = [this](const Ip &ip) {
        auto it = m_where.constFind(ip);
        if (it == m_where.cend())
            it = m_where.insert(ip, where(ip, m_links, m_addresses));
        return *it;
    };
    if (!m_fresh)
        for (const auto &socket : ended) {
            auto flow = m_flows.find(socket.cookie);
            if (flow == m_flows.end()) { // it came and went between two readings: whose it was isn't told
                if (socket.peerPort == 0 || (!socket.received && !socket.sent) || m_round <= 2) // or it ended before the window came
                    continue;
                const Owner owner = Programs::gone();
                program(owner);
                flow = m_flows.insert(socket.cookie, {.socket = socket, .program = owner.key, .where = place(socket.peer), .since = now});
                flow->socket.received = flow->socket.sent = 0;
            }
            count(*flow, socket, seconds);
            m_flows.erase(flow);
        }

    m_doors.clear();
    for (const auto &socket : std::as_const(sockets)) {
        const Owner *known = socket.inode ? m_programs.of(socket.inode) : nullptr;
        if (socket.listening) {
            if (socket.ownPort) {
                const Owner owner = known ? *known : Programs::user(socket.user);
                program(owner);
                m_doors.append({socket, owner.key, owner.process, owner.pid});
            }
            continue;
        }
        auto flow = m_flows.find(socket.cookie);
        if (flow == m_flows.end()) {
            flow = m_flows.insert(socket.cookie, {.socket = socket, .where = place(socket.peer), .since = now, .old = m_fresh});
            if (!m_fresh && socket.received >= 0)
                flow->socket.received = flow->socket.sent = 0;
        }
        if (flow->program.isEmpty() || (known && flow->program != known->key)) { // it is handed on, or was found only now
            const Owner owner = known ? *known : socket.inode ? Programs::user(socket.user) : Programs::gone(); // without its program the kernel says root
            program(owner);
            flow->program = owner.key;
            flow->process = owner.process;
            flow->pid = owner.pid;
        }
        flow->round = m_round;
        flow->socket.delay = socket.delay;
        count(*flow, socket, seconds);
        Program &of = m_all[flow->program];
        ++of.flows[flow->where <= Inside];
        if (socket.received < 0)
            ++of.untold[flow->where <= Inside];
    }
    // its end may be told only with the next reading
    m_flows.removeIf([this](const auto &it) { return it->round + 1 < m_round; });
    m_fresh = false;

    if (seconds <= 0) {
        if (!m_pastDown.isEmpty()) { // a hole for the time when nobody looked
            constexpr qreal hole = std::numeric_limits<qreal>::quiet_NaN();
            push(m_pastDown, hole);
            push(m_pastUp, hole);
            for (auto &one : m_all)
                for (const int in : {0, 1})
                    push(one.pastDown[in], hole), push(one.pastUp[in], hole);
        }
        return;
    }
    push(m_pastDown, m_down);
    push(m_pastUp, m_up);
    for (auto &one : m_all)
        for (const int in : {0, 1})
            push(one.pastDown[in], one.down[in]), push(one.pastUp[in], one.up[in]);
}

static QString word(Traffic::Where where)
{
    return where == Traffic::Self ? u"self"_s : where == Traffic::Inside ? u"inside"_s : where == Traffic::Private ? u"private"_s : u"internet"_s;
}

Traffic::View Traffic::view(const Want &want) const
{
    View out;
    const QString words = want.words.trimmed();
    QHash<QString, int> open; // doors to the network
    int openAll = 0;

    // doors: the same one for IPv4 and IPv6 is one line
    struct Line {
        QVariantMap map;
        int reach, port;
        QStringList at;
    };
    QHash<QString, Line> lines;
    for (const Door &door : m_doors) {
        const Kernel::Socket &s = door.socket;
        int reach = s.own.any() || s.own.group() ? Internet : where(s.own, m_links, m_addresses);
        if (reach == Self && !s.own.loopback()) { // bound to one of the own addresses: whoever reaches that one
            reach = Internet;
            for (const auto &address : m_addresses)
                if (address.ip == s.own)
                    if (const auto link = std::ranges::find(m_links, address.link, &Kernel::Link::index); link != m_links.cend() && (link->kind == "bridge" || link->kind == "veth"))
                        reach = Inside;
        }
        const bool udp = s.kind == Kernel::Socket::Udp, temporary = udp && s.ownPort >= m_firstTemporary && s.ownPort <= m_lastTemporary;
        const QString key = u"%1/%2/%3"_s.arg(udp ? u"udp"_s : u"tcp"_s).arg(s.ownPort).arg(door.program);
        Line &line = lines[key];
        if (line.map.isEmpty()) {
            const Owner &owner = m_all.constFind(door.program)->owner;
            line = {{{u"key"_s, key}, {u"udp"_s, udp}, {u"port"_s, s.ownPort}, {u"service"_s, service(s.ownPort, udp)}, {u"name"_s, owner.name}, {u"icon"_s, owner.icon}, {u"program"_s, owner.key}, {u"process"_s, door.process}, {u"pid"_s, door.pid}, {u"temporary"_s, temporary}}, reach, s.ownPort, {}};
        }
        line.reach = qMax(line.reach, reach);
        const QString at = s.own.any() ? (s.own.six ? u"::"_s : u"0.0.0.0"_s) : s.own.text();
        if (!line.at.contains(at))
            line.at << at;
    }
    QList<Line> sorted;
    for (Line &line : lines) {
        line.map[u"reach"_s] = line.reach >= Private ? u"network"_s : line.reach == Inside ? u"inside"_s : u"self"_s;
        line.map[u"at"_s] = line.at.join(u", "_s);
        if (line.reach >= Private && !line.map[u"temporary"_s].toBool()) {
            ++open[line.map[u"program"_s].toString()];
            ++openAll;
        }
        const QVariantMap &m = line.map;
        if (words.isEmpty() || QString::number(line.port) == words || m[u"name"_s].toString().contains(words, Qt::CaseInsensitive) || m[u"service"_s].toString().contains(words, Qt::CaseInsensitive) || m[u"process"_s].toString().contains(words, Qt::CaseInsensitive))
            sorted << line;
    }
    if (want.page == u"ports"_s) {
        std::ranges::sort(sorted, [](const Line &a, const Line &b) {
            const auto rank = [](const Line &l) { return std::tuple(l.map[u"temporary"_s].toBool(), l.reach < Private, -l.reach, l.port, l.map[u"udp"_s].toBool(), l.map[u"program"_s].toString()); };
            return rank(a) < rank(b);
        });
        for (const Line &line : std::as_const(sorted))
            out.doors << line.map;
    }

    const auto of = [&](const auto (&two)[2]) { return want.inside ? two[0] + two[1] : two[0]; };
    const auto fits = [&](const Flow &flow) {
        return flow.round == m_round && (words.isEmpty() || flow.socket.peer.text().startsWith(words) || QString::number(flow.socket.peerPort) == words || flow.process.contains(words, Qt::CaseInsensitive));
    };
    if (want.page == u"traffic"_s) {
        QSet<QString> found; // by one of its connections
        if (!words.isEmpty())
            for (const Flow &flow : m_flows)
                if ((want.inside || flow.where > Inside) && fits(flow))
                    found.insert(flow.program);
        const auto line = [&](const Program &p) {
            return QVariantMap{{u"key"_s, p.owner.key}, {u"name"_s, p.owner.name}, {u"icon"_s, p.owner.icon}, {u"down"_s, of(p.down)}, {u"up"_s, of(p.up)}, {u"totalDown"_s, of(p.totalDown)}, {u"totalUp"_s, of(p.totalUp)}, {u"flows"_s, of(p.flows)}, {u"untold"_s, of(p.untold)}, {u"open"_s, open.value(p.owner.key)}};
        };
        QList<const Program *> list;
        for (const Program &p : m_all)
            if ((of(p.flows) || of(p.totalDown) || of(p.totalUp)) && (words.isEmpty() || p.owner.name.contains(words, Qt::CaseInsensitive) || found.contains(p.owner.key)))
                list << &p;
        std::ranges::sort(list, [&](const Program *a, const Program *b) {
            const double speed = of(a->down) + of(a->up) - of(b->down) - of(b->up), total = double(of(a->totalDown) + of(a->totalUp) - of(b->totalDown) - of(b->totalUp));
            if (want.sort != u"name"_s) {
                const double first = want.sort == u"total"_s ? total : want.sort == u"flows"_s ? of(a->flows) - of(b->flows) : speed;
                if (const double d = first != 0 ? first : total; d != 0)
                    return want.down ? d > 0 : d < 0;
            }
            const int n = a->owner.name.localeAwareCompare(b->owner.name);
            return n ? (want.sort == u"name"_s && want.down ? n > 0 : n < 0) : a->owner.key < b->owner.key;
        });
        for (const Program *p : std::as_const(list))
            out.programs << line(*p);

        if (const auto p = m_all.constFind(want.opened); p != m_all.cend()) {
            out.program = line(*p);
            QVariantList pastDown, pastUp;
            for (qsizetype i = 0; i < p->pastDown[0].size(); ++i) {
                pastDown << (want.inside ? p->pastDown[0][i] + p->pastDown[1][i] : p->pastDown[0][i]);
                pastUp << (want.inside ? p->pastUp[0][i] + p->pastUp[1][i] : p->pastUp[0][i]);
            }
            out.program[u"pastDown"_s] = pastDown;
            out.program[u"pastUp"_s] = pastUp;
            const bool byName = p->owner.name.contains(words, Qt::CaseInsensitive);
            QList<const Flow *> flows;
            for (const Flow &flow : m_flows)
                if (flow.program == want.opened && (want.inside || flow.where > Inside) && (byName ? flow.round == m_round : fits(flow)))
                    flows << &flow;
            std::ranges::sort(flows, [](const Flow *a, const Flow *b) { return std::tuple(-qMax(0.0, a->down) - qMax(0.0, a->up), -a->countedDown - a->countedUp, a->socket.cookie) < std::tuple(-qMax(0.0, b->down) - qMax(0.0, b->up), -b->countedDown - b->countedUp, b->socket.cookie); });
            out.hidden = int(qMax<qsizetype>(0, flows.size() - Most));
            for (const Flow *flow : std::as_const(flows).first(qMin<qsizetype>(Most, flows.size()))) {
                const Kernel::Socket &s = flow->socket;
                const bool udp = s.kind == Kernel::Socket::Udp;
                out.connections << QVariantMap{{u"key"_s, QString::number(s.cookie)}, {u"ip"_s, s.peer.text()}, {u"port"_s, s.peerPort}, {u"service"_s, service(s.peerPort, udp)}, {u"ownPort"_s, s.ownPort}, {u"udp"_s, udp}, {u"where"_s, word(flow->where)}, {u"told"_s, s.received >= 0}, {u"down"_s, flow->down}, {u"up"_s, flow->up}, {u"totalDown"_s, s.received}, {u"totalUp"_s, s.sent}, {u"delay"_s, s.delay < 0 ? -1.0 : s.delay / 1000.0}, {u"age"_s, flow->old ? -1.0 : (m_last - flow->since) / 1000.0}, {u"process"_s, flow->process}, {u"pid"_s, flow->pid}};
            }
        }
    }
    int flows = 0;
    for (const Flow &flow : m_flows)
        flows += flow.round == m_round && (want.inside || flow.where > Inside);
    out.now = {{u"down"_s, m_down}, {u"up"_s, m_up}, {u"totalDown"_s, m_totalDown}, {u"totalUp"_s, m_totalUp}, {u"pastDown"_s, QVariant::fromValue(m_pastDown)}, {u"pastUp"_s, QVariant::fromValue(m_pastUp)}, {u"connections"_s, flows}, {u"open"_s, openAll}, {u"whole"_s, m_whole}, {u"missed"_s, m_missed || !m_ending.works()}, {u"hardware"_s, !m_bytes.isEmpty()}};
    return out;
}
