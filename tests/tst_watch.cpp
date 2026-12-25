// SPDX-License-Identifier: GPL-3.0-or-later
#include "lab.h"
#include "watch.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusReply>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QSignalSpy>
#include <QTemporaryDir>

using namespace Qt::StringLiterals;

namespace
{
const QByteArray RouterMac = QByteArray::fromHex("b827eb000001"), LampMac = QByteArray::fromHex("b827eb000020");
QByteArray mac(int i) { return QByteArray::fromHex("b827eb0001") + char(i); }
QByteArray made(int i) { return QByteArray::fromHex("da00000000") + char(i); }
constexpr Watch::Pace Quick{100, 1500, 100, 3600'000};
}

// Takes the place of the desktop that shows notifications
class Bell : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.Notifications")

public:
    struct Notice {
        QString title, text;
        QStringList actions;
    };
    QList<Notice> notices;

public Q_SLOTS:
    Q_SCRIPTABLE uint Notify(const QString &, uint, const QString &, const QString &title, const QString &text, const QStringList &actions, const QVariantMap &, int)
    {
        notices << Notice{title, text, actions};
        return uint(notices.size());
    }

Q_SIGNALS:
    Q_SCRIPTABLE void ActionInvoked(uint number, const QString &action);
};

class TestWatch : public QObject
{
    Q_OBJECT
    Bell m_bell;

    // the network is known with its router; a ping made the kernel know the router too
    void settle(Lab::Net &net, bool watch)
    {
        net.add("192.168.77.1", {.mac = RouterMac});
        const int fd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
        const auto to = Lab::address("192.168.77.1", 9);
        sendto(fd, "", 0, 0, reinterpret_cast<const sockaddr *>(&to), sizeof to);
        close(fd);
        QString key;
        QTRY_VERIFY(!(key = Network::all(false).value(0).key()).isEmpty());
        QVERIFY(Book::change([&](Book &book) { book.networks = {{key, u"Home"_s, watch, {{Maker::text(RouterMac), {}, {}, u"192.168.77.1"_s, 1, 1}}}}; }));
        net.clear();
    }

private Q_SLOTS:
    void initTestCase()
    {
        if (!QDBusConnection::sessionBus().isConnected())
            QSKIP("there is no session bus: run it with dbus-run-session");
        QVERIFY(QDBusConnection::sessionBus().registerObject(u"/org/freedesktop/Notifications"_s, &m_bell, QDBusConnection::ExportScriptableContents));
        QVERIFY(QDBusConnection::sessionBus().registerService(u"org.freedesktop.Notifications"_s));
    }
    void init()
    {
        QFile::remove(Book::path());
        m_bell.notices.clear();
    }

    void endsWithoutWork() // nobody chose a network: the service goes away
    {
        LAB_NET(net, "192.168.77.10", "255.255.255.0", "192.168.77.1")
        for (const bool known : {false, true}) {
            if (known)
                settle(net, false);
            Watch watch(Quick, nullptr);
            QSignalSpy idle(&watch, &Watch::idle);
            QVERIFY(watch.start());
            QCOMPARE(idle.count(), 1);
            net.knock("192.168.77.20", LampMac);
            QTest::qWait(500);
            QCOMPARE(m_bell.notices.size(), 0);
            QCOMPARE(Book::read().networks.value(0).devices.size(), known ? 1 : 0);
        }
    }

    void tellsOnce()
    {
        LAB_NET(net, "192.168.77.10", "255.255.255.0", "192.168.77.1")
        settle(net, true);
        Watch watch(Quick, nullptr);
        QSignalSpy changed(&watch, &Watch::Changed);
        QVERIFY(watch.start());
        QTest::qWait(400);
        QCOMPARE(m_bell.notices.size(), 0); // the router is known
        net.add("192.168.77.20", {.mac = LampMac});
        net.knock("192.168.77.20", LampMac);
        QTRY_COMPARE(m_bell.notices.size(), 1);
        QCOMPARE(m_bell.notices[0].title, u"New device in your network"_s);
        QVERIFY(m_bell.notices[0].text.contains(u"192.168.77.20"_s));
        QCOMPARE(m_bell.notices[0].actions.value(0), u"default"_s);
        const auto state = QJsonDocument::fromJson(watch.State().toUtf8());
        QCOMPARE(state[u"fresh"_s].toArray().size(), 1);
        QCOMPARE(state[u"watching"_s].toArray().size(), 1);
        QCOMPARE(Book::read().networks[0].devices.size(), 2);

        // the same one again, also with another address: not a word, not even after a new start
        net.knock("192.168.77.20", LampMac);
        net.knock("192.168.77.33", LampMac);
        QTest::qWait(1800);
        Watch again(Quick, nullptr);
        QVERIFY(again.start());
        net.knock("192.168.77.34", LampMac);
        QTest::qWait(500);
        QCOMPARE(m_bell.notices.size(), 1);
        watch.Seen();
        QCOMPARE(QJsonDocument::fromJson(watch.State().toUtf8())[u"fresh"_s].toArray().size(), 0);

        // It sent nothing. What the kernel says by itself is an answer, or the check of a neighbour that spoke to it
        const auto packets = net.packets();
        for (const auto &p : packets)
            QVERIFY2(p.kind == 0x0806 && (p.flags == 2 || p.target == Lab::ip("192.168.77.20") || p.target == Lab::ip("192.168.77.33") || p.target == Lab::ip("192.168.77.34") || p.target == Lab::ip("192.168.77.1")), QByteArray::number(p.target, 16));
    }

    void manyAtOnce()
    {
        LAB_NET(net, "192.168.77.10", "255.255.255.0", "192.168.77.1")
        settle(net, true);
        Watch watch(Quick, nullptr);
        QVERIFY(watch.start());
        for (int i = 0; i < 9; ++i)
            net.knock(("192.168.77." + QByteArray::number(40 + i)).constData(), mac(i));
        QTRY_COMPARE(m_bell.notices.size(), 1);
        QCOMPARE(m_bell.notices[0].title, u"9 new devices in your network"_s);
        QCOMPARE(m_bell.notices[0].text.count(u'\n'), 4); // four, and how many more
        // more of them wait for the next time
        net.knock("192.168.77.60", mac(60));
        QTest::qWait(300);
        net.knock("192.168.77.61", mac(61));
        QTest::qWait(500);
        QCOMPARE(m_bell.notices.size(), 1);
        QTRY_COMPARE(m_bell.notices.size(), 2);
        QCOMPARE(m_bell.notices[1].title, u"2 new devices in your network"_s);
    }

    void phones() // with a new made up address each time
    {
        LAB_NET(net, "192.168.77.10", "255.255.255.0", "192.168.77.1")
        settle(net, true);
        Watch watch({100, 300, 100, 3600'000}, nullptr);
        QVERIFY(watch.start());
        for (int i = 0; i < 4; ++i) {
            net.knock(("192.168.77." + QByteArray::number(40 + i)).constData(), made(i));
            QTest::qWait(600);
        }
        QCOMPARE(m_bell.notices.size(), 1);
        QCOMPARE(Book::read().networks[0].devices.size(), 5); // all are listed
        net.knock("192.168.77.20", LampMac); // another one is still told
        QTRY_COMPARE(m_bell.notices.size(), 2);
    }

    void onlyThisNetwork()
    {
        LAB_NET(net, "192.168.77.10", "255.255.255.0", "192.168.77.1")
        settle(net, true);
        // the same range behind another router is of somebody else
        QVERIFY(Book::change([&](Book &book) { book.networks[0].key.replace(0, 12, u"b827eb0000ff"_s); }));
        Watch watch(Quick, nullptr);
        QVERIFY(watch.start());
        net.knock("192.168.77.20", LampMac);
        QTest::qWait(700);
        QCOMPARE(m_bell.notices.size(), 0);
        QCOMPARE(Book::read().networks[0].devices.size(), 1);
        QCOMPARE(QJsonDocument::fromJson(watch.State().toUtf8())[u"watching"_s].toArray().size(), 0);
        // this one is known, but only the other one is to be watched
        QVERIFY(Book::change([&](Book &book) {
            auto here = book.networks[0];
            here.key.replace(0, 12, QString::fromLatin1(RouterMac.toHex()));
            here.watch = false;
            book.networks << here;
        }));
        QTest::qWait(400);
        net.knock("192.168.77.21", LampMac);
        QTest::qWait(500);
        QCOMPARE(m_bell.notices.size(), 0);
        QCOMPARE(QJsonDocument::fromJson(watch.State().toUtf8())[u"watching"_s].toArray().size(), 0);
    }

    void turnedOff() // while it runs
    {
        LAB_NET(net, "192.168.77.10", "255.255.255.0", "192.168.77.1")
        settle(net, true);
        Watch watch(Quick, nullptr);
        QSignalSpy idle(&watch, &Watch::idle);
        QVERIFY(watch.start());
        QVERIFY(Book::change([](Book &book) { book.networks[0].watch = false; }));
        QTRY_COMPARE(idle.count(), 1);
        net.knock("192.168.77.20", LampMac);
        QTest::qWait(500);
        QCOMPARE(m_bell.notices.size(), 0);
        QCOMPARE(Book::read().networks[0].devices.size(), 1);
    }

    void manyMadeUp() // somebody floods the table with inventions; not the real one, that all namespaces share with the computer
    {
        LAB_NET(net, "192.168.77.10", "255.255.255.0", "192.168.77.1")
        settle(net, true);
        Watch watch(Quick, nullptr);
        QVERIFY(watch.start());
        auto one = Kernel::neighbours().value(0);
        QCOMPARE(one.ip.text(), u"192.168.77.1"_s);
        for (int i = 0; i < 4000; ++i) {
            one.mac = QByteArray::fromHex("b827eb") + char(2) + char(i >> 8) + char(i);
            watch.meet({one});
        }
        QTRY_COMPARE(m_bell.notices.size(), 1);
        QCOMPARE(Book::read().networks[0].devices.size(), 501); // with the router
        QCOMPARE(QJsonDocument::fromJson(watch.State().toUtf8())[u"fresh"_s].toArray().size(), 50);
    }

    void service() // the program itself, as systemd starts it
    {
        LAB_NET(net, "192.168.77.10", "255.255.255.0", "192.168.77.1")
        QProcess nothing;
        nothing.start(QStringLiteral(DAEMON));
        QVERIFY(nothing.waitForFinished(5000)); // nothing to watch
        QCOMPARE(nothing.exitCode(), 0);
        settle(net, true);
        QProcess daemon;
        daemon.setProcessChannelMode(QProcess::ForwardedErrorChannel);
        daemon.start(QStringLiteral(DAEMON));
        const auto bus = QDBusConnection::sessionBus();
        const QString name = QStringLiteral(APP_ID);
        QTRY_VERIFY(bus.interface()->isServiceRegistered(name));
        QDBusInterface face(name, u"/Network"_s, name);
        QTRY_VERIFY(QDBusReply<QString>(face.call(u"State"_s)).value().contains(u"\"watching\":[\"lab0\"]"_s));
        net.knock("192.168.77.20", LampMac);
        QTRY_COMPARE_WITH_TIMEOUT(m_bell.notices.size(), 1, 8000);
        QProcess second;
        second.start(QStringLiteral(DAEMON));
        QVERIFY(second.waitForFinished(5000));
        QCOMPARE(second.exitCode(), 1); // one is enough
        QVERIFY(Book::change([](Book &book) { book.networks.clear(); }));
        QVERIFY(daemon.waitForFinished(8000));
        QCOMPARE(daemon.exitCode(), 0);
    }
};

LAB_MAIN(TestWatch, QCoreApplication)
#include "tst_watch.moc"
