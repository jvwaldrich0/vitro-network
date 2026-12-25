// SPDX-License-Identifier: GPL-3.0-or-later
// The real window over an invented network: what a click sends, and that nothing is sent without one.
#include "desk.h"
#include "lab.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>

using namespace Qt::StringLiterals;

namespace
{
QStringList warnings;
void hear(QtMsgType type, const QMessageLogContext &, const QString &text)
{
    if (type == QtFatalMsg)
        fprintf(stderr, "%s\n%s\n", qPrintable(warnings.join(u'\n')), qPrintable(text));
    if (type >= QtWarningMsg && !text.contains("portal"_L1) && !text.contains("propagateSizeHints"_L1) && !text.contains("locale"_L1) && !text.contains("platform plugin"_L1) && !text.contains("raise()"_L1) && !text.contains("requestActivate"_L1))
        warnings << text;
}
const QByteArray RouterMac = QByteArray::fromHex("b827eb000001"), LampMac = QByteArray::fromHex("b827eb000020");
const QByteArray Nasty = "<img src=\"http://192.0.2.9/x\"><b>lamp";

struct Glass { // the window, and somebody in front of it
    std::unique_ptr<Desk> desk = std::make_unique<Desk>();
    std::unique_ptr<QQmlApplicationEngine> engine = std::make_unique<QQmlApplicationEngine>();
    QQuickWindow *window = nullptr;

    Glass()
    {
        engine->setInitialProperties({{u"desk"_s, QVariant::fromValue(desk.get())}});
        engine->loadFromModule("VitroNetwork", "Main");
        window = qobject_cast<QQuickWindow *>(engine->rootObjects().value(0));
        if (!window || !QTest::qWaitForWindowExposed(window))
            qFatal("no window");
        window->requestActivate();
        QTest::qWait(50);
    }
    ~Glass()
    {
        engine.reset();
        desk.reset();
    }
    template<typename Match> static QQuickItem *find(QQuickItem *in, const Match &match)
    {
        if (!in->isVisible())
            return nullptr;
        if (match(in))
            return in;
        const auto children = in->childItems();
        for (QQuickItem *child : children)
            if (QQuickItem *found = find(child, match))
                return found;
        return nullptr;
    }
    template<typename Match> QQuickItem *find(const Match &match) const { return find(window->contentItem(), match); }
    QQuickItem *button(const QString &text) const
    {
        QQuickItem *last = nullptr; // what is on top
        find([&](QQuickItem *item) {
            const QMetaObject *meta = item->metaObject();
            const bool clicks = meta->indexOfSignal("clicked()") >= 0 || meta->indexOfSignal("toggled(bool)") >= 0 || item->property("chosen").isValid() || meta->indexOfMethod("choose()") >= 0;
            if (item->isEnabled() && clicks && (item->property("text").toString() == text || item->property("label").toString() == text || item->property("name").toString() == text || item->property("modelData").toMap().value(u"name"_s) == text))
                last = item;
            return false;
        });
        return last;
    }
    void hit(const QQuickItem *item) const { QTest::mouseClick(window, Qt::LeftButton, {}, item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint()); }
    bool click(const QString &text, int most = 3000) const
    {
        QQuickItem *item = nullptr;
        if (!QTest::qWaitFor([&] { return (item = button(text)); }, most))
            return false;
        QTest::qWait(350); // until it stands still
        if ((item = button(text)))
            hit(item);
        return item;
    }
    bool says(const QString &text, int most = 5000) const
    {
        return QTest::qWaitFor([&] { return find([&](QQuickItem *item) { return item->property("text").toString().contains(text); }) != nullptr; }, most);
    }
    // Nothing that a stranger wrote is read as a page: that could load a picture from anywhere
    QString rich() const
    {
        const auto *item = find([&](QQuickItem *item) { return item->property("textFormat").isValid() && item->property("textFormat").toInt() != Qt::PlainText && item->inherits("QQuickText"); });
        return item ? item->property("text").toString() + u'!' : QString();
    }
    void key(Qt::Key key, Qt::KeyboardModifiers with = {}) const
    {
        QTest::keyClick(window, key, with);
        QTest::qWait(50);
    }
    void go(const QString &page) const { QMetaObject::invokeMethod(window, "go", QVariant(page)); }
    bool asking() const { return window->property("sheetOpen").toBool(); }
    bool idle(int most = 20000) const { return QTest::qWaitFor([&] { return desk->work().isEmpty(); }, most); }
};

QByteArray two(int value) { return QByteArray(1, char(value >> 8)) + char(value); }
QByteArray named(const QByteArray &question, const QByteArray &name)
{
    const QByteArray words = char(name.size()) + name + '\0';
    return question.first(2) + two(0x8400) + two(1) + two(1) + two(0) + two(0) + question.sliced(12) + two(0xc00c) + two(12) + two(1) + two(0) + two(60) + two(int(words.size())) + words;
}
void furnish(Lab::Net &net)
{
    net.add("192.168.77.9", {.mac = RouterMac});
    net.add("192.168.77.11", {.mac = LampMac, .open = {80}, .say = [](int port, const QByteArray &question) { return port == 5353 ? named(question, Nasty) : QByteArray(); }});
}
QByteArray told() // to systemctl
{
    QFile file(QDir::homePath() + u"/told"_s);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}
}

class Service : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "io.github.jvwaldrich0.VitroNetwork")

public:
    int seen = 0;

public Q_SLOTS:
    Q_SCRIPTABLE void Seen() { ++seen; }
};

class TestWindow : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        qInstallMessageHandler(hear);
        if (Lab::trouble.isEmpty())
            QVERIFY(Lab::pings());
    }
    void init()
    {
        warnings.clear();
        QFile::remove(Book::path());
        QFile::remove(QDir::homePath() + u"/told"_s);
    }
    void cleanup() { QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join(u'\n'))); }

    void looksAreFree() // each page and size, without a packet
    {
        LAB_NET(net, "192.168.77.10", "255.255.255.248", "192.168.77.9")
        furnish(net);
        Glass g;
        for (const int width : {1080, 700, 380})
            for (const QString &page : {u"traffic"_s, u"ports"_s, u"devices"_s, u"quality"_s}) {
                g.window->resize(width, 600);
                g.go(page);
                QTest::qWait(400);
                QCOMPARE(g.desk->property("page").toString(), page);
                QCOMPARE(g.rich(), QString());
            }
        g.go(u"devices"_s);
        QVERIFY(g.says(u"No cable or Wi-Fi is connected"_s)); // it isn't one, so it is only used when it is chosen
        QVERIFY(!g.button(u"Look for devices"_s));
        QVERIFY(g.click(u"Choose another network…"_s));
        QVERIFY(g.click(u"lab0  192.168.77.8/29  · VPN"_s));
        QVERIFY(g.says(u"Nothing was asked yet"_s));
        QCOMPARE(net.packets().size(), 0);
        QVERIFY(!QFile::exists(Book::path()));
        QCOMPARE(told(), QByteArray());
    }

    void aQuestionFirst()
    {
        LAB_NET(net, "192.168.77.10", "255.255.255.248", "192.168.77.9")
        furnish(net);
        Glass g;
        g.go(u"devices"_s);
        QTRY_VERIFY(g.desk->known());
        g.desk->choose(0);
        QVERIFY(g.click(u"Look for devices"_s));
        QVERIFY(g.says(u"Is “lab0” your network?"_s));
        QCOMPARE(g.rich(), QString());
        QVERIFY(g.click(u"Cancel"_s));
        QTRY_VERIFY(!g.asking());
        g.key(Qt::Key_F5); // the same question
        QTRY_VERIFY(g.asking());
        g.key(Qt::Key_Escape);
        QTRY_VERIFY(!g.asking());
        QTest::qWait(300);
        QCOMPARE(net.packets().size(), 0);

        QVERIFY(g.click(u"Look for devices"_s));
        QVERIFY(g.click(u"Not mine, but I may"_s));
        QTRY_COMPARE(g.desk->work(), u"devices"_s);
        QVERIFY(g.idle());
        QVERIFY(g.says(u"2 device"_s));
        QVERIFY(g.says(QString::fromUtf8(Nasty))); // as it is written
        QCOMPARE(g.rich(), QString());
        QVERIFY(!QFile::exists(Book::path()));
        QVERIFY(!g.button(u"Tell me when a new device appears"_s)); // only in one's own network
        QVERIFY(g.click(u"Look for devices"_s)); // it asks again: nothing was kept
        QTRY_VERIFY(g.asking());
    }

    void seenThere() // who opens the devices has seen the new ones; the service hears it
    {
        auto bus = QDBusConnection::sessionBus();
        if (!bus.isConnected())
            QSKIP("there is no session bus: run it with dbus-run-session");
        LAB_NET(net, "192.168.77.10", "255.255.255.248", "192.168.77.9")
        Service service;
        QVERIFY(bus.registerObject(u"/Network"_s, &service, QDBusConnection::ExportScriptableContents) && bus.registerService(QStringLiteral(APP_ID)));
        Glass g;
        g.go(u"traffic"_s);
        QTest::qWait(300);
        QCOMPARE(service.seen, 0);
        g.go(u"devices"_s);
        QTRY_VERIFY(service.seen > 0);
        bus.unregisterService(QStringLiteral(APP_ID));
    }

    void own()
    {
        LAB_NET(net, "192.168.77.10", "255.255.255.248", "192.168.77.9")
        furnish(net);
        Glass g;
        g.go(u"devices"_s);
        QTRY_VERIFY(g.desk->known());
        g.desk->choose(0);
        QVERIFY(g.click(u"Look for devices"_s));
        QVERIFY(g.click(u"Yes, it is mine"_s));
        QTRY_COMPARE(g.desk->work(), u"devices"_s);
        QVERIFY(g.idle());
        QTRY_COMPARE(Book::read().networks.size(), 1);
        QCOMPARE(told(), QByteArray());

        // the ports of the lamp: a question, then only the lamp
        net.clear();
        QVERIFY(g.says(QString::fromUtf8(Nasty)));
        g.hit(g.find([](QQuickItem *item) { return item->property("text").toString() == QString::fromUtf8(Nasty) && item->property("textFormat").isValid(); }));
        QVERIFY(g.click(u"Look for open ports…"_s));
        QVERIFY(g.says(u"hangs up at once"_s));
        QCOMPARE(g.rich(), QString());
        QCOMPARE(net.packets().size(), 0);
        QVERIFY(g.click(u"Look"_s));
        QTRY_COMPARE(g.desk->work(), u"ports"_s);
        QVERIFY(g.idle());
        QVERIFY(g.says(u"80  http"_s));
        const auto packets = net.packets();
        QVERIFY(!packets.isEmpty());
        for (const auto &p : packets)
            QCOMPARE(p.target, Lab::ip("192.168.77.11"));

        QVERIFY(g.click(u"Give it a name…"_s));
        QTRY_VERIFY(g.asking());
        QTest::qWait(300);
        g.key(Qt::Key_A, Qt::ControlModifier);
        for (const char c : "Lamp"_ba)
            QTest::keyClick(g.window, c);
        g.key(Qt::Key_Return);
        QTRY_COMPARE(Book::read().networks[0].find(Maker::text(LampMac))->given, u"Lamp"_s);
        QVERIFY(g.says(u"Lamp"_s));

        // the service: off, until the question is answered with yes
        QVERIFY(!Book::read().watched());
        QVERIFY(g.click(u"Tell me when a new device appears"_s));
        QVERIFY(g.says(u"Tell you about new devices?"_s));
        QCOMPARE(told(), QByteArray());
        QVERIFY(g.click(u"Tell me"_s));
        QTRY_VERIFY(Book::read().watched());
        QTRY_COMPARE(told(), "--user enable --now vitro-network.service\n"_ba);
        QVERIFY(g.click(u"Tell me when a new device appears"_s));
        QTRY_VERIFY(!Book::read().watched());
        QTRY_VERIFY(told().endsWith("--user disable --now vitro-network.service\n"));

        QVERIFY(g.click(u"Forget this network…"_s));
        QVERIFY(g.click(u"Forget it"_s));
        QTRY_COMPARE(Book::read().networks.size(), 0);
    }

    void quality()
    {
        LAB_NET(net, "192.168.77.10", "255.255.255.248", "192.168.77.9")
        furnish(net);
        Desk::around = {Ip::parse(u"192.0.2.7"_s), 5, u"/nonexistent"_s};
        Glass g;
        g.go(u"quality"_s);
        QVERIFY(g.says(u"How good is the connection?"_s));
        QCOMPARE(net.packets().size(), 0);
        QVERIFY(g.click(u"Measure"_s));
        QTRY_COMPARE(g.desk->work(), u"quality"_s);
        QVERIFY(g.idle());
        QVERIFY(g.says(u"Everything is fine"_s));
        QVERIFY(g.says(u"5 of 5 came back"_s));
        QCOMPARE(g.rich(), QString());
        net.remove("192.168.77.9");
        QVERIFY(g.click(u"Measure again"_s));
        QTRY_COMPARE(g.desk->work(), u"quality"_s);
        QVERIFY(g.idle());
        QVERIFY(g.says(u"Nothing answers"_s));
    }

    void foreign() // no button at all
    {
        LAB_NET(net, "192.0.2.10", "255.255.255.0", "192.0.2.1")
        Glass g;
        g.go(u"devices"_s);
        QTRY_VERIFY(g.desk->known());
        g.desk->choose(0);
        QVERIFY(g.says(u"public addresses"_s));
        QVERIFY(!g.button(u"Look for devices"_s));
        g.key(Qt::Key_F5);
        QTest::qWait(300);
        QVERIFY(!g.asking());
        g.desk->look(true); // nor from behind
        QVERIFY(g.idle());
        QCOMPARE(net.packets().size(), 0);
    }

    void traffic()
    {
        LAB_NET(net, "192.168.77.10", "255.255.255.248", "192.168.77.9")
        Lab::set("lo", nullptr, nullptr);
        const int door = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
        auto at = Lab::address("0.0.0.0", 18080);
        QCOMPARE(bind(door, reinterpret_cast<const sockaddr *>(&at), sizeof at), 0);
        QCOMPARE(listen(door, 4), 0);
        const int one = Lab::dial("127.0.0.1", 18080);
        QVERIFY(one >= 0);
        Glass g;
        QTRY_VERIFY(g.desk->now().contains(u"whole"_s));
        QVERIFY(!g.says(u"tst_window"_s, 1000)); // not with the outside
        QVERIFY(g.click(u"Also inside this computer"_s));
        QVERIFY(g.says(u"tst_window"_s));
        g.key(Qt::Key_2, Qt::ControlModifier);
        QVERIFY(g.says(u"18080"_s));
        QVERIFY(g.says(u"1 port"_s));
        QCOMPARE(g.rich(), QString());
        close(one);
        close(door);
        QTRY_VERIFY(g.says(u"No port is open"_s));
        QCOMPARE(net.packets().size(), 0);
    }
};

LAB_MAIN(TestWindow, QGuiApplication)
#include "tst_window.moc"
