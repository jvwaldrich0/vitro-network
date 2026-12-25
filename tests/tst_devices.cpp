// SPDX-License-Identifier: GPL-3.0-or-later
#include "ask.h"
#include "book.h"
#include "desk.h"
#include "lab.h"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtConcurrentRun>
#include <sys/stat.h>

using namespace Qt::StringLiterals;

namespace
{
const QByteArray RouterMac = QByteArray::fromHex("b827eb000001"), LampMac = QByteArray::fromHex("b827eb000020"), PhoneMac = QByteArray::fromHex("da0000000021"), BoxMac = QByteArray::fromHex("b827eb000022");

QByteArray two(int value) { return QByteArray(1, char(value >> 8)) + char(value); }
QByteArray named(const QByteArray &question, const QByteArrayList &name) // an answer to a question for a name
{
    QByteArray words;
    for (const auto &label : name)
        words += char(label.size()) + label;
    words += '\0';
    return question.first(2) + two(0x8400) + two(1) + two(1) + two(0) + two(0) + question.sliced(12) + two(0xc00c) + two(12) + two(1) + two(0) + two(60) + two(int(words.size())) + words;
}
QByteArray windows(const QByteArray &question, const QByteArray &name)
{
    return question.first(2) + two(0x8400) + two(0) + two(1) + two(0) + two(0) + question.sliced(12, 34) + two(0x21) + two(1) + two(0) + two(0) + two(19) + char(1) + name.leftJustified(15, ' ') + '\0' + two(0x0400);
}

Network here(const QString &interface = u"lab0"_s)
{
    for (const Network &network : Network::all())
        if (network.interface == interface)
            return network;
    return {};
}
QStringList ips(const Probe::Found &found)
{
    QStringList out;
    for (const auto &device : found.devices)
        out << device.ips.constFirst().text();
    return out;
}
// A home with a router that knows some names, a lamp, a phone that hides and doesn't answer a ping, and a computer
void furnish(Lab::Net &net)
{
    net.add("192.168.77.1", {.mac = RouterMac, .say = [](int port, const QByteArray &question) {
        if (port != 53)
            return QByteArray();
        const bool lamp = question.contains(QByteArray("\x02" "20", 3)), box = question.contains(QByteArray("\x02" "22", 3));
        return named(question, lamp ? QByteArrayList{"lamp-from-router", "lan"} : box ? QByteArrayList{"box-from-router", "lan"} : QByteArrayList{});
    }});
    net.add("192.168.77.20", {.mac = LampMac, .open = {80, 8080}, .silent = {443, 22}, .say = [](int port, const QByteArray &question) { return port == 5353 ? named(question, {"kitchen-lamp", "local"}) : QByteArray(); }});
    net.add("192.168.77.21", {.mac = PhoneMac, .ping = false});
    net.add("192.168.77.22", {.mac = BoxMac, .say = [](int port, const QByteArray &question) { return port == 137 ? windows(question, "BOX") : QByteArray(); }});
}
}

class TestDevices : public QObject
{
    Q_OBJECT

public:
    explicit TestDevices(bool cable)
        : m_cable(cable)
    {
    }

private:
    bool m_cable;

private Q_SLOTS:
    void init()
    {
        QFile::remove(Book::path());
        if (Lab::trouble.isEmpty())
            QVERIFY(QTest::currentTestFunction() == "withoutPing"_ba || Lab::pings()); // nobody may in a new namespace, and it can't be taken back
    }

    void withoutPing()
    {
        LAB_NET(net, "192.168.77.10", "255.255.255.224", "192.168.77.1")
        furnish(net);
        const auto found = Probe::devices(here(), false);
        QCOMPARE(found.trouble, QString());
        QCOMPARE(ips(found).size(), 4);
        const auto packets = net.packets();
        for (const auto &p : packets)
            QVERIFY(p.kind == 0x0806 || (p.protocol == 17 && p.ttl == 1));
        QCOMPARE(Probe::quality(false).trouble, u"denied"_s);
    }

    void nothingUntilAsked()
    {
        LAB_NET(net, "192.168.77.10", "255.255.255.224", "192.168.77.1")
        furnish(net);
        Desk desk;
        for (const QString &page : {u"traffic"_s, u"ports"_s, u"devices"_s, u"quality"_s}) {
            desk.setPage(page);
            desk.setWatched(true);
            desk.readNetworks();
            QTest::qWait(700);
        }
        QCOMPARE(desk.networks().size(), 1);
        QCOMPARE(desk.networks().constFirst().toMap()[u"range"_s].toString(), u"192.168.77.0/27"_s);
        QCOMPARE(desk.networks().constFirst().toMap()[u"mine"_s].toBool(), false);
        QCOMPARE(net.packets().size(), 0);
        QVERIFY(!QFile::exists(Book::path()));
    }

    void finds()
    {
        LAB_NET(net, "192.168.77.10", "255.255.255.224", "192.168.77.1")
        furnish(net);
        const Network network = here();
        QCOMPARE(network.refused(), QString());
        QList<double> steps;
        const auto found = Probe::devices(network, false, [&](double part) { steps << part; });
        QCOMPARE(found.trouble, QString());
        QCOMPARE(found.asked, 29); // 30 addresses, without the own one
        QCOMPARE(ips(found), QStringList({u"192.168.77.1"_s, u"192.168.77.20"_s, u"192.168.77.21"_s, u"192.168.77.22"_s}));
        QCOMPARE(found.devices[0].mac, RouterMac);
        QCOMPARE(found.devices[1].mac, LampMac);
        QVERIFY(found.devices[1].delay >= 0 && found.devices[1].delay < 200);
        QCOMPARE(found.devices[2].delay, -1.0); // it is there, and doesn't answer a ping
        // the device itself knows best, then the router, then Windows
        QCOMPARE(found.devices[1].host, u"kitchen-lamp"_s);
        QCOMPARE(found.devices[1].from, u"mdns"_s);
        QCOMPARE(found.devices[2].host, QString());
        QCOMPARE(found.devices[3].host, u"box-from-router"_s);
        QVERIFY(std::ranges::is_sorted(steps) && steps.constLast() <= 1.0001);

        // all that was sent stays in the network, asks one address at a time, and isn't a flood
        QHash<quint32, int> asked;
        int names = 0;
        const auto packets = net.packets();
        for (const auto &p : packets) {
            QVERIFY2(p.target > Lab::ip("192.168.77.0") && p.target < Lab::ip("192.168.77.31"), QByteArray::number(p.target, 16));
            if (p.kind == 0x0806)
                continue;
            QCOMPARE(p.ttl, 1);
            QVERIFY(p.protocol == 1 || p.protocol == 17);
            if (p.protocol == 1)
                ++asked[p.target];
            else {
                ++names;
                QVERIFY(p.port == 5353 || p.port == 137 || (p.port == 53 && p.target == Lab::ip("192.168.77.1")));
            }
        }
        QVERIFY(names > 0);
        for (const int times : std::as_const(asked))
            QVERIFY(times <= 2);
        QHash<quint32, qint64> first;
        for (const auto &p : packets)
            if (p.kind == 0x0806 && !first.contains(p.target))
                first.insert(p.target, p.at);
        QCOMPARE(first.size(), 29);
        const auto [early, late] = std::ranges::minmax(first.values());
        QVERIFY2(late - early >= 28 * 14, QByteArray::number(late - early));
    }

    void bigNetwork()
    {
        LAB_NET(net, "192.168.77.10", "255.255.0.0", "192.168.77.1")
        furnish(net);
        net.add("192.168.78.5", {.mac = QByteArray::fromHex("b827eb000099")});
        const Network network = here();
        QVERIFY(network.cut());
        const auto found = Probe::devices(network, false);
        QCOMPARE(found.asked, 253);
        QCOMPARE(ips(found).size(), 4);
        const auto packets = net.packets();
        for (const auto &p : packets)
            QVERIFY(p.target >> 8 == Lab::ip("192.168.77.0") >> 8);
    }

    void refuses_data()
    {
        QTest::addColumn<QByteArray>("ip");
        QTest::addColumn<QByteArray>("mask");
        QTest::addColumn<bool>("tunnel");
        QTest::addColumn<QString>("why");
        QTest::newRow("public") << "192.0.2.10"_ba << "255.255.255.0"_ba << false << u"public"_s;
        QTest::newRow("provider") << "100.64.3.10"_ba << "255.255.255.0"_ba << false << u"public"_s;
        QTest::newRow("alone") << "192.168.77.10"_ba << "255.255.255.255"_ba << false << u"alone"_s;
        QTest::newRow("two") << "192.168.77.10"_ba << "255.255.255.254"_ba << false << u"alone"_s;
        QTest::newRow("vpn") << "10.8.0.2"_ba << "255.255.255.0"_ba << true << u"tunnel"_s;
    }
    void refuses()
    {
        QFETCH(QByteArray, ip);
        QFETCH(QByteArray, mask);
        QFETCH(bool, tunnel);
        QFETCH(QString, why);
        LAB_NET(net, ip.constData(), mask.constData(), nullptr, tunnel)
        const Network network = here();
        QCOMPARE(network.refused(), why);
        QCOMPARE(Probe::devices(network, false).trouble, why);
        QCOMPARE(Probe::ports(network, LampMac, Ip::v4(network.own.number() ^ 1), false).trouble, why);
        QCOMPARE(net.packets().size(), 0);
        Desk desk;
        desk.readNetworks();
        QTRY_VERIFY(desk.known());
        QCOMPARE(desk.chosen(), -1); // it isn't chosen by itself
    }

    void anotherNetworkMeanwhile()
    {
        LAB_NET(net, "192.168.77.10", "255.255.255.0", "192.168.77.1")
        furnish(net);
        const Network network = here();
        auto run = QtConcurrent::run([&] { return Probe::devices(network, false); });
        QTRY_VERIFY(net.packets().size() > 20);
        const QByteArray foreign = QByteArray::fromHex("b827eb0000ff");
        net.add("192.168.50.1", {.mac = foreign});
        Lab::set("lab0", "192.168.50.10", "255.255.255.0"); // as when it changes to another Wi-Fi
        Lab::route("192.168.50.1");
        QTRY_VERIFY_WITH_TIMEOUT(run.isFinished(), 2000);
        QCOMPARE(run.result().trouble, u"moved"_s);
        QCOMPARE(run.result().devices.size(), 0);
        const auto late = net.packets();
        for (const auto &p : late) // nothing of the old one went out through the new router
            QVERIFY(p.kind == 0x0806 || p.to != foreign);
        net.clear();
        QTest::qWait(300);
        QCOMPARE(Probe::devices(network, false).trouble, u"moved"_s); // and it doesn't begin again
        QCOMPARE(Probe::ports(network, LampMac, Ip::parse(u"192.168.77.20"_s), false).trouble.isEmpty(), false);
        const auto packets = net.packets();
        for (const auto &p : packets)
            QVERIFY(p.port == 0 || p.port == 9);
    }

    void stops()
    {
        LAB_NET(net, "192.168.77.10", "255.255.255.0", "192.168.77.1")
        furnish(net);
        const Network network = here();
        Probe::Stop stop = false;
        auto run = QtConcurrent::run([&] { return Probe::devices(network, stop); });
        QTRY_VERIFY(net.packets().size() > 50);
        stop = true;
        QTRY_VERIFY_WITH_TIMEOUT(run.isFinished(), 500);
        QCOMPARE(run.result().trouble, u"stopped"_s);
    }

    void severalAddresses()
    {
        LAB_NET(net, "192.168.77.10", "255.255.255.224", "192.168.77.1")
        furnish(net);
        net.add("192.168.77.25", {.mac = LampMac});
        const auto found = Probe::devices(here(), false);
        QCOMPARE(found.devices.size(), 4);
        QCOMPARE(found.devices[1].ips, QList<Ip>({Ip::parse(u"192.168.77.20"_s), Ip::parse(u"192.168.77.25"_s)}));
    }

    void liars()
    {
        LAB_NET(net, "192.168.77.10", "255.255.255.224", "192.168.77.1")
        net.add("192.168.77.1", {.mac = RouterMac});
        // terminal codes, a right-to-left trick, a tag, and far too long
        net.add("192.168.77.20", {.mac = LampMac, .say = [](int port, const QByteArray &question) { return port == 5353 ? named(question, {"<b>\x1b[31m\xe2\x80\xaegpj"_ba, "local"}) : QByteArray(); }});
        // the wrong number, and an answer to what wasn't asked
        net.add("192.168.77.21", {.mac = PhoneMac, .say = [](int port, const QByteArray &question) { return port == 5353 ? "xx" + named(question, {"wrong"}).sliced(2) : QByteArray(); }});
        net.add("192.168.77.22", {.mac = BoxMac, .say = [](int port, const QByteArray &question) { return port == 5353 ? named(question.first(12) + "\x01" "9" + question.sliced(15), {"wrong"}) : port == 137 ? windows(question, "BO\nX") : QByteArray(); }});
        net.add("192.168.77.23", {.mac = QByteArray::fromHex("b827eb000023"), .say = [](int, const QByteArray &question) { return question.first(2) + QByteArray(1400, char(0xc0)); }});
        const auto found = Probe::devices(here(), false);
        QCOMPARE(found.devices.size(), 5);
        QCOMPARE(found.devices[1].host, u"<b>\u241b[31m<U+202E>gpj"_s);
        QCOMPARE(found.devices[2].host, QString());
        QCOMPARE(found.devices[3].host, u"BO\u240aX"_s);
        QCOMPARE(found.devices[4].host, QString());
    }

    void ports()
    {
        LAB_NET(net, "192.168.77.10", "255.255.255.224", "192.168.77.1")
        furnish(net);
        std::atomic_int waiting = 0;
        const auto answer = Probe::ports(here(), LampMac, Ip::parse(u"192.168.77.20"_s), false);
        QCOMPARE(answer.trouble, QString());
        QCOMPARE(answer.ports.size(), Probe::usual().size());
        QList<int> open, silent;
        for (const auto &port : answer.ports)
            if (port.state != Probe::Port::Closed)
                (port.state == Probe::Port::Open ? open : silent) << port.number;
        QCOMPARE(open, QList<int>({80, 8080}));
        QCOMPARE(silent, QList<int>({22, 443}));
        // it only knocks: no word is said, nobody else is asked, and only the usual ports
        const auto packets = net.packets();
        QHash<int, int> greetings;
        for (const auto &p : packets) {
            QCOMPARE(p.target, Lab::ip("192.168.77.20"));
            if (p.kind != 0x0800)
                continue;
            QCOMPARE(p.ttl, 1);
            if (p.protocol != 6)
                continue;
            QVERIFY(Probe::usual().contains(p.port));
            QCOMPARE(p.data.size(), 0);
            if (p.flags & 2)
                ++greetings[p.port];
        }
        QCOMPARE(greetings.size(), Probe::usual().size());
        for (auto it = greetings.cbegin(); it != greetings.cend(); ++it)
            QVERIFY2(it.value() <= (silent.contains(it.key()) ? 3 : 1), QByteArray::number(it.key()));
    }

    void fewAtOnce()
    {
        LAB_NET(net, "192.168.77.10", "255.255.255.224", "192.168.77.1")
        net.add("192.168.77.20", {.mac = LampMac, .silent = QSet<int>(Probe::usual().cbegin(), Probe::usual().cend())});
        const Network network = here();
        Probe::Stop stop = false;
        auto run = QtConcurrent::run([&] { return Probe::ports(network, LampMac, Ip::parse(u"192.168.77.20"_s), stop); });
        QTest::qWait(1000); // the first ones are still waiting
        stop = true;
        QTRY_VERIFY_WITH_TIMEOUT(run.isFinished(), 500);
        QCOMPARE(run.result().trouble, u"stopped"_s);
        QSet<int> tried;
        const auto packets = net.packets();
        for (const auto &p : packets)
            if (p.protocol == 6)
                tried << p.port;
        QCOMPARE(tried.size(), 8);
    }

    void onlyThatInterface() // two networks with the same addresses: what is asked for in one doesn't go to the other
    {
        LAB_NET(net, "192.168.88.12", "255.255.0.0")
        if (!m_cable)
            QSKIP("no cable between two networks can be made here (veth)");
        Lab::set("lab1", nullptr, nullptr, true); // 192.168.88.0/24, which the kernel prefers
        net.add("192.168.88.20", {.mac = LampMac});
        const auto found = Probe::devices(here(), false);
        const auto answer = Probe::ports(here(), LampMac, Ip::parse(u"192.168.88.20"_s), false);
        Lab::set("lab1", nullptr, nullptr, false);
        QCOMPARE(ips(found), QStringList{u"192.168.88.20"_s}); // and not 192.168.88.1, at the end of the cable
        QCOMPARE(answer.ports.size(), Probe::usual().size());
    }

    void portsOfAnother_data()
    {
        QTest::addColumn<QString>("ip");
        QTest::addColumn<bool>("sends");
        QTest::newRow("other hardware there") << u"192.168.77.22"_s << true;
        QTest::newRow("nobody there") << u"192.168.77.29"_s << true;
        QTest::newRow("outside") << u"192.168.78.20"_s << false;
        QTest::newRow("internet") << u"192.0.2.20"_s << false;
        QTest::newRow("this computer") << u"192.168.77.10"_s << false;
        QTest::newRow("everybody") << u"192.168.77.31"_s << false;
    }
    void portsOfAnother()
    {
        QFETCH(QString, ip);
        QFETCH(bool, sends);
        LAB_NET(net, "192.168.77.10", "255.255.255.224", "192.168.77.1")
        furnish(net);
        const auto answer = Probe::ports(here(), LampMac, Ip::parse(ip), false);
        QCOMPARE(answer.trouble, u"gone"_s);
        QCOMPARE(answer.ports.size(), 0);
        const auto packets = net.packets();
        QCOMPARE(!packets.isEmpty(), sends);
        for (const auto &p : packets)
            QVERIFY(p.protocol != 6);
    }

    void quality()
    {
        LAB_NET(net, "192.168.77.10", "255.255.255.224", "192.168.77.1")
        int number = 0;
        net.add("192.168.77.1", {.mac = RouterMac, .say = [](int port, const QByteArray &question) { return port == 53 ? question.first(2) + two(0x8180) + two(1) + two(1) + two(0) + two(0) + question.sliced(12) + two(0xc00c) + two(1) + two(1) + two(0) + two(60) + two(4) + QByteArray::fromHex("c0000201") : QByteArray(); }, .lose = [&] { return ++number % 4 == 0; }});
        QFile resolver(QDir::tempPath() + u"/resolv-%1"_s.arg(getpid()));
        QVERIFY(resolver.open(QIODevice::WriteOnly) && resolver.write("# of a test\nnameserver 192.168.77.1\n") > 0);
        resolver.close();
        const Probe::Around around{Ip::parse(u"192.0.2.7"_s), 10, resolver.fileName()};
        const auto q = Probe::quality(false, {}, around);
        QCOMPARE(q.trouble, QString());
        QCOMPARE(q.gateway.ip.text(), u"192.168.77.1"_s);
        QCOMPARE(q.gateway.sent + q.world.sent, 20);
        QCOMPARE(q.gateway.came + q.world.came, 15); // every fourth one is lost
        QVERIFY(q.gateway.least >= 0 && q.gateway.least <= q.gateway.middle && q.gateway.middle <= q.gateway.most);
        QCOMPARE(q.asked, 5);
        QCOMPARE(q.answered, 5);
        QVERIFY(q.name >= 0 && q.name < 200);
        const auto packets = net.packets();
        for (const auto &p : packets)
            QVERIFY(p.target == Lab::ip("192.168.77.1") || p.target == Lab::ip("192.0.2.7"));

        Lab::route("192.168.77.1", false);
        net.clear();
        QCOMPARE(Probe::quality(false, {}, around).trouble, u"offline"_s);
        QCOMPARE(net.packets().size(), 0);
        resolver.remove();
    }

    void nameOf()
    {
        LAB_NET(net, "192.168.77.10", "255.255.255.224", "192.168.77.1")
        net.add("192.168.77.1", {.mac = RouterMac, .say = [](int port, const QByteArray &question) { return port == 53 ? named(question, {"web", "example", "org"}) : QByteArray(); }});
        QFile resolver(QDir::tempPath() + u"/resolv-%1"_s.arg(getpid()));
        QVERIFY(resolver.open(QIODevice::WriteOnly) && resolver.write("nameserver 192.168.77.1\n") > 0);
        resolver.close();
        QString trouble;
        QCOMPARE(Probe::nameOf(Ip::parse(u"192.0.2.7"_s), &trouble, resolver.fileName()), u"web.example.org"_s);
        QCOMPARE(trouble, QString());
        net.remove("192.168.77.1");
        QCOMPARE(Probe::nameOf(Ip::parse(u"192.0.2.7"_s), &trouble, resolver.fileName()), QString());
        QCOMPARE(trouble, u"silent"_s);
        resolver.remove();
    }

    void remembers()
    {
        LAB_NET(net, "192.168.77.10", "255.255.255.224", "192.168.77.1")
        furnish(net);
        Desk desk;
        QSignalSpy found(&desk, &Desk::foundChanged);
        desk.readNetworks();
        QTRY_COMPARE(desk.networks().size(), 1);
        desk.choose(0);
        desk.look(false); // only this once
        QCOMPARE(desk.work(), u"devices"_s);
        QTRY_COMPARE_WITH_TIMEOUT(desk.work(), QString(), 20000);
        QTRY_COMPARE(desk.devices()->rowCount(), 5); // with this computer
        QVERIFY(!QFile::exists(Book::path()));
        QVERIFY(!desk.networks().constFirst().toMap()[u"mine"_s].toBool());

        desk.look(true);
        QTRY_COMPARE_WITH_TIMEOUT(desk.work(), QString(), 20000);
        QTRY_VERIFY(desk.networks().constFirst().toMap()[u"mine"_s].toBool());
        QVERIFY(!desk.networks().constFirst().toMap()[u"watch"_s].toBool()); // nobody asked for that
        struct stat info;
        QCOMPARE(stat(Book::path().toLocal8Bit().constData(), &info), 0);
        QCOMPARE(int(info.st_mode & 0777), 0600);
        Book book = Book::read();
        QCOMPARE(book.networks.size(), 1);
        QCOMPARE(book.networks[0].devices.size(), 4);
        const auto line = [&](const QByteArray &mac) {
            for (int i = 0; i < desk.devices()->rowCount(); ++i)
                if (const auto one = desk.devices()->at(i); one[u"mac"_s] == Maker::text(mac))
                    return one;
            return QVariantMap();
        };
        QCOMPARE(line(RouterMac)[u"router"_s].toBool(), true);
        QCOMPARE(line(LampMac)[u"new"_s].toBool(), false); // all of them are, the first time
        QCOMPARE(line(PhoneMac)[u"shuffled"_s].toBool(), true);
        desk.rename(Maker::text(LampMac), u"  Lamp \u202e "_s);
        QCOMPARE(line(LampMac)[u"given"_s].toString(), u"Lamp <U+202E>"_s);

        const QByteArray late = QByteArray::fromHex("b827eb000030");
        net.remove("192.168.77.20");
        net.add("192.168.77.29", {.mac = late});
        QTest::qWait(100);
        Lab::set("lab0", nullptr, nullptr, false); // forget the neighbours
        Lab::set("lab0", nullptr, nullptr, true);
        Lab::route("192.168.77.1");
        desk.look(true);
        QTRY_COMPARE_WITH_TIMEOUT(desk.work(), QString(), 20000);
        QTRY_COMPARE(line(late)[u"new"_s].toBool(), true);
        QCOMPARE(line(LampMac)[u"now"_s].toBool(), false); // still listed, with its name
        QCOMPARE(line(LampMac)[u"given"_s].toString(), u"Lamp <U+202E>"_s);
        QCOMPARE(line(BoxMac)[u"new"_s].toBool(), false);

        net.clear();
        desk.tryPorts(Maker::text(LampMac)); // it isn't there now
        desk.tryPorts(u"00:11:22:33:44:55"_s); // was never there
        desk.tryPorts(u"192.0.2.1"_s);
        QCOMPARE(desk.work(), QString());
        QCOMPARE(net.packets().size(), 0);
        desk.forget();
        QCOMPARE(Book::read().networks.size(), 0);
    }

    void knownRouterOnly() // the same range elsewhere isn't the same network
    {
        LAB_NET(net, "192.168.77.10", "255.255.255.224", "192.168.77.1")
        Network one = here();
        QCOMPARE(one.key(), QString()); // who the router is isn't known yet, and nobody is asked for it
        QCOMPARE(net.packets().size(), 0);
        one.gatewayMac = RouterMac;
        Network other = one;
        other.gatewayMac = BoxMac;
        QVERIFY(!one.key().isEmpty() && one.key() != other.key());
    }
};

int main(int argc, char **argv)
{
    Lab::enter();
    const bool cable = Lab::second();
    if (cable)
        Lab::set("lab1", nullptr, nullptr, false); // only one test needs it
    else if (Lab::trouble.contains("veth"))
        Lab::trouble.clear();
    QTemporaryDir home;
    Lab::settle(home.path().toLocal8Bit());
    QGuiApplication app(argc, argv);
    TestDevices test(cable);
    return QTest::qExec(&test, argc, argv);
}
#include "tst_devices.moc"
