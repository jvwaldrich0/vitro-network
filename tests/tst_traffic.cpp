// SPDX-License-Identifier: GPL-3.0-or-later
#include "lab.h"
#include "traffic.h"

#include <QCoreApplication>
#include <QTemporaryDir>
#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;

namespace
{
struct Fd {
    int fd;
    ~Fd() { close(); }
    void close()
    {
        if (fd >= 0)
            ::close(fd);
        fd = -1;
    }
};

Fd door(int family, const char *ip, int type, int port)
{
    Fd out{socket(family, type | SOCK_CLOEXEC, 0)};
    const int on = 1;
    int good;
    if (family == AF_INET6) {
        sockaddr_in6 own{};
        own.sin6_family = AF_INET6;
        own.sin6_port = htons(quint16(port));
        inet_pton(AF_INET6, ip, &own.sin6_addr);
        setsockopt(out.fd, IPPROTO_IPV6, IPV6_V6ONLY, &on, sizeof on);
        good = bind(out.fd, reinterpret_cast<const sockaddr *>(&own), sizeof own);
    } else {
        const auto own = Lab::address(ip, port);
        good = bind(out.fd, reinterpret_cast<const sockaddr *>(&own), sizeof own);
    }
    if (good != 0 || (type == SOCK_STREAM && listen(out.fd, 8) != 0))
        qFatal("no door at %s:%d: %s", ip, port, strerror(errno));
    return out;
}

QVariantMap line(const QVariantList &all, const QString &key, const QVariant &value)
{
    for (const auto &one : all)
        if (one.toMap()[key] == value)
            return one.toMap();
    return {};
}
}

class TestTraffic : public QObject
{
    Q_OBJECT
    QString m_own; // the key of this program

    QVariantMap own(const Traffic &traffic, bool inside = false)
    {
        return line(traffic.view({.page = u"traffic"_s, .inside = inside}).programs, u"key"_s, m_own);
    }
    static double sum(const Traffic &traffic, const QString &what)
    {
        double out = 0;
        const auto all = traffic.view({.page = u"traffic"_s}).programs;
        for (const auto &one : all)
            out += one.toMap()[what].toDouble();
        return out;
    }

private Q_SLOTS:
    void initTestCase() { m_own = Programs::read(int(getpid())).key; }

    void init() // what the test before closed is still being taken down
    {
        QTRY_VERIFY([] {
            QList<Kernel::Socket> all;
            return Kernel::sockets(all) && std::ranges::none_of(all, [](const auto &s) { return s.peerPort != 0; });
        }());
    }

    void knownSizes()
    {
        if (!Lab::trouble.isEmpty())
            QSKIP(Lab::trouble.constData());
        Fd before{Lab::dial("192.0.2.50")};
        QVERIFY(Lab::exchange(before.fd, 70'000, 90'000)); // before the window: not of its time
        Traffic traffic;
        traffic.read(1000);
        QCOMPARE(own(traffic)[u"totalDown"_s].toLongLong(), 0);
        QCOMPARE(own(traffic)[u"flows"_s].toInt(), 1);
        QVERIFY(Lab::exchange(before.fd, 500'000, 3'000'000));
        traffic.read(3000); // two seconds later
        QVariantMap one = own(traffic);
        QCOMPARE(one[u"totalDown"_s].toLongLong(), 3'000'000);
        QCOMPARE(one[u"totalUp"_s].toLongLong(), 500'008); // with the two numbers
        QCOMPARE(one[u"down"_s].toDouble(), 1'500'000.0);
        QCOMPARE(one[u"up"_s].toDouble(), 250'004.0);
        const auto view = traffic.view({.page = u"traffic"_s, .opened = m_own});
        QCOMPARE(view.connections.size(), 1);
        const QVariantMap flow = view.connections.constFirst().toMap();
        QCOMPARE(flow[u"ip"_s].toString(), u"192.0.2.50"_s);
        QCOMPARE(flow[u"port"_s].toInt(), 7000);
        QCOMPARE(flow[u"where"_s].toString(), u"internet"_s);
        QCOMPARE(flow[u"totalDown"_s].toLongLong(), 3'090'000); // since it began, as the kernel says
        QCOMPARE(flow[u"totalUp"_s].toLongLong(), 570'016);
        QCOMPARE(flow[u"age"_s].toDouble(), -1.0); // older than the window
        QCOMPARE(flow[u"pid"_s].toInt(), int(getpid()));
        QVERIFY(flow[u"delay"_s].toDouble() > 0);
        traffic.read(4000);
        QCOMPARE(own(traffic)[u"down"_s].toDouble(), 0.0);
        QCOMPARE(own(traffic)[u"totalDown"_s].toLongLong(), 3'000'000);
    }

    void ended() // between two readings
    {
        if (!Lab::trouble.isEmpty())
            QSKIP(Lab::trouble.constData());
        if (!Kernel::Ending().works())
            QSKIP("this kernel doesn't tell about connections that end");
        Traffic traffic;
        traffic.read(1000);
        QList<int> fds;
        for (int i = 0; i < 20; ++i)
            fds << Lab::dial("192.0.2.50");
        traffic.read(2000);
        QCOMPARE(own(traffic)[u"flows"_s].toInt(), 20);
        for (int i = 0; i < 20; ++i) {
            QVERIFY(Lab::exchange(fds[i], 1000, 100'000));
            if (i % 2)
                close(fds[i]);
            if (i % 5 == 0)
                traffic.read(3000 + i * 100);
        }
        for (int i = 0; i < 4; ++i)
            traffic.read(6000 + i * 1000);
        // each byte once, though half of them are gone (the end of a connection counts as one more)
        const qint64 down = own(traffic)[u"totalDown"_s].toLongLong();
        QVERIFY2(down >= 2'000'000 && down <= 2'000'020, QByteArray::number(down));
        QCOMPARE(own(traffic)[u"flows"_s].toInt(), 10);
        for (int i = 0; i < 20; i += 2)
            close(fds[i]);

        // it came and went between two readings: counted, but whose it was isn't invented
        Traffic later;
        later.read(1000);
        const int early = Lab::dial("192.0.2.50");
        QVERIFY(Lab::exchange(early, 1000, 300'000));
        close(early);
        QTest::qWait(100);
        later.read(1300); // until here it can also have ended before the window came, with all that it had: not counted
        QVERIFY2(sum(later, u"totalDown"_s) <= 20, QByteArray::number(sum(later, u"totalDown"_s)));
        const int quick = Lab::dial("192.0.2.50");
        QVERIFY(Lab::exchange(quick, 1000, 400'000));
        close(quick);
        QTest::qWait(100);
        later.read(2000);
        later.read(3000);
        const auto list = later.view({.page = u"traffic"_s}).programs;
        const auto one = line(list, u"key"_s, Programs::gone().key);
        QVERIFY2(one[u"totalDown"_s].toLongLong() >= 400'000 && one[u"totalDown"_s].toLongLong() <= 400'020, one[u"totalDown"_s].toByteArray());
        QCOMPARE(list.size(), 1); // neither of this program nor of root, whom the kernel names for it
    }

    void places()
    {
        if (!Lab::trouble.isEmpty())
            QSKIP(Lab::trouble.constData());
        const Fd listener = door(AF_INET, "127.0.0.1", SOCK_STREAM, 17001);
        const Fd self{Lab::dial("127.0.0.1", 17001)}, other{accept(listener.fd, nullptr, nullptr)}, inside{Lab::dial("192.168.88.1")}, outside{Lab::dial("192.0.2.50")};
        QVERIFY(self.fd >= 0 && other.fd >= 0 && inside.fd >= 0 && outside.fd >= 0);
        Traffic traffic;
        traffic.read(1000);
        QCOMPARE(own(traffic)[u"flows"_s].toInt(), 1);
        QCOMPARE(own(traffic, true)[u"flows"_s].toInt(), 4);
        QStringList where;
        const auto all = traffic.view({.page = u"traffic"_s, .opened = m_own, .inside = true}).connections;
        for (const auto &one : all)
            where << one.toMap()[u"where"_s].toString();
        where.sort();
        QCOMPARE(where, QStringList({u"inside"_s, u"internet"_s, u"self"_s, u"self"_s}));

        const auto links = Kernel::links();
        const auto addresses = Kernel::addresses();
        const auto place = [&](const QString &ip) { return Traffic::where(Ip::parse(ip), links, addresses); };
        QCOMPARE(place(u"192.168.88.10"_s), Traffic::Self);
        QCOMPARE(place(u"192.168.5.5"_s), Traffic::Private);
        QCOMPARE(place(u"100.100.1.1"_s), Traffic::Private);
        QCOMPARE(place(u"fe80::1"_s), Traffic::Private);
        QCOMPARE(place(u"fd12::1"_s), Traffic::Private);
        QCOMPARE(place(u"2001:db8::1"_s), Traffic::Internet);
    }

    void doors()
    {
        if (!Lab::trouble.isEmpty())
            QSKIP(Lab::trouble.constData());
        const Fd everywhere = door(AF_INET, "0.0.0.0", SOCK_STREAM, 17010), also = door(AF_INET6, "::", SOCK_STREAM, 17010), self = door(AF_INET, "127.0.0.1", SOCK_STREAM, 17011), self6 = door(AF_INET6, "::1", SOCK_STREAM, 17012), cable = door(AF_INET, "192.168.88.10", SOCK_STREAM, 17013), udp = door(AF_INET, "0.0.0.0", SOCK_DGRAM, 17014), moment = door(AF_INET, "0.0.0.0", SOCK_DGRAM, 0);
        Traffic traffic;
        traffic.read(1000);
        const auto view = traffic.view({.page = u"ports"_s});
        const auto reach = [&](int port) { return line(view.doors, u"port"_s, port)[u"reach"_s].toString(); };
        QCOMPARE(view.doors.size(), 6);
        QCOMPARE(reach(17010), u"network"_s);
        QCOMPARE(line(view.doors, u"port"_s, 17010)[u"at"_s].toString().split(u", "_s).size(), 2);
        QCOMPARE(reach(17011), u"self"_s);
        QCOMPARE(reach(17012), u"self"_s);
        QCOMPARE(reach(17013), u"inside"_s);
        QCOMPARE(reach(17014), u"network"_s);
        QCOMPARE(line(view.doors, u"port"_s, 17014)[u"udp"_s].toBool(), true);
        QCOMPARE(line(view.doors, u"temporary"_s, true)[u"udp"_s].toBool(), true);
        QCOMPARE(view.now[u"open"_s].toInt(), 2); // without the one of a moment
        QCOMPARE(view.doors.constFirst().toMap()[u"port"_s].toInt(), 17010);
        QCOMPARE(line(view.doors, u"port"_s, 17010)[u"pid"_s].toInt(), int(getpid()));
        QCOMPARE(traffic.view({.page = u"ports"_s, .words = u"17011"_s}).doors.size(), 1);
        QCOMPARE(line(traffic.view({.page = u"traffic"_s, .inside = true}).programs, u"key"_s, m_own), QVariantMap()); // a door isn't a connection
    }

    void untold() // the kernel doesn't count for UDP: no number is shown
    {
        if (!Lab::trouble.isEmpty())
            QSKIP(Lab::trouble.constData());
        const Fd udp{socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0)};
        const auto to = Lab::address("192.0.2.50", 7001);
        QCOMPARE(::connect(udp.fd, reinterpret_cast<const sockaddr *>(&to), sizeof to), 0);
        Traffic traffic;
        traffic.read(1000);
        send(udp.fd, "hello", 5, MSG_NOSIGNAL);
        traffic.read(2000);
        QCOMPARE(own(traffic)[u"untold"_s].toInt(), 1);
        const auto flow = traffic.view({.page = u"traffic"_s, .opened = m_own}).connections.value(0).toMap();
        QCOMPARE(flow[u"told"_s].toBool(), false);
        QCOMPARE(flow[u"totalDown"_s].toLongLong(), -1);
        QCOMPARE(sum(traffic, u"totalUp"_s), 0.0);
    }

    void aWhileWithoutLooking()
    {
        if (!Lab::trouble.isEmpty())
            QSKIP(Lab::trouble.constData());
        const Fd one{Lab::dial("192.0.2.50")};
        Traffic traffic;
        traffic.read(1000);
        traffic.read(2000);
        traffic.rest();
        QVERIFY(Lab::exchange(one.fd, 0, 1'000'000));
        traffic.read(100'000);
        QCOMPARE(own(traffic)[u"down"_s].toDouble(), 0.0); // the time isn't known, so neither is the speed
        QCOMPARE(own(traffic)[u"totalDown"_s].toLongLong(), 1'000'000);
        QVERIFY(std::isnan(traffic.view({}).now[u"pastDown"_s].value<QList<qreal>>().constLast()));
    }

    void finds()
    {
        if (!Lab::trouble.isEmpty())
            QSKIP(Lab::trouble.constData());
        const Fd one{Lab::dial("192.0.2.50")};
        Traffic traffic;
        traffic.read(1000);
        const auto count = [&](const QString &words) { return traffic.view({.page = u"traffic"_s, .opened = m_own, .words = words}).programs.size(); };
        QCOMPARE(count({}), 1);
        QCOMPARE(count(u"192.0.2"_s), 1);
        QCOMPARE(count(u"7000"_s), 1);
        QCOMPARE(count(u"198.51.100.1"_s), 0);
        QCOMPARE(traffic.view({.page = u"traffic"_s, .opened = u"app:not-there"_s}).program.size(), 0);
    }

    void others()
    {
        QCOMPARE(Programs::user(0).key, u"user:root"_s);
        QCOMPARE(Programs::user(4123456).name, u"4123456"_s);
        QCOMPARE(Traffic::service(443, false), u"https"_s);
        QCOMPARE(Programs::read(int(getpid())).process, u"tst_traffic"_s);
        QVERIFY(Programs::read(999'999'999).key.startsWith(u"run:"_s)); // gone already
    }
};

int main(int argc, char **argv)
{
    Lab::enter();
    Lab::second();
    QTemporaryDir home;
    Lab::settle(home.path().toLocal8Bit());
    QCoreApplication app(argc, argv);
    TestTraffic test;
    return QTest::qExec(&test, argc, argv);
}
#include "tst_traffic.moc"
