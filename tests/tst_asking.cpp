// SPDX-License-Identifier: GPL-3.0-or-later
#include "ask.h"
#include "book.h"
#include "network.h"
#include "text.h"

#include <QFile>
#include <QRandomGenerator>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>

using namespace Qt::StringLiterals;

namespace
{
QByteArray hex(const char *text) { return QByteArray::fromHex(text); }
const Ip Lamp = Ip::parse(u"192.168.77.20"_s);
}

// What strangers say, and what is read of it
class TestAsking : public QObject
{
    Q_OBJECT
    QTemporaryDir m_home;

private Q_SLOTS:
    void initTestCase() { qputenv("XDG_DATA_HOME", m_home.path().toLocal8Bit()); }
    void init() { QFile::remove(Book::path()); }

    void questions()
    {
        QCOMPARE(Ask::backwards(Lamp).join('.'), "20.77.168.192.in-addr.arpa"_ba);
        QCOMPARE(Ask::backwards(Ip::parse(u"2001:db8::1"_s)).join('.'), "1.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.8.b.d.0.1.0.0.2.ip6.arpa"_ba);
        QCOMPARE(Ask::dns(0x1234, {"one", "one"}, 1, true), hex("123401000001000000000000036f6e65036f6e65000001 0001"));
        QCOMPARE(Ask::windows(7).size(), 50);
    }

    void answers()
    {
        const auto name = Ask::backwards(Lamp);
        const QByteArray question = Ask::dns(9, name, 12, false);
        const QByteArray good = hex("000984000001000100000000") + question.sliced(12) + hex("c00c000c00010000003c0006") + hex("046c616d7000");
        const auto answer = Ask::answer(good, 9, name, 12);
        QVERIFY(answer);
        QCOMPARE(answer->name, QByteArrayList{"lamp"});
        QVERIFY(!Ask::answer(good, 10, name, 12)); // of another question
        QVERIFY(!Ask::answer(good, 9, Ask::backwards(Ip::parse(u"192.168.77.21"_s)), 12));
        QVERIFY(!Ask::answer(question, 9, name, 12)); // a question isn't an answer
        for (qsizetype i = 0; i < good.size(); ++i) // cut anywhere
            if (const auto cut = Ask::answer(good.first(i), 9, name, 12))
                QVERIFY(cut->name.isEmpty());
        // no such name
        const auto none = Ask::answer(hex("000981830001000000000000") + question.sliced(12), 9, name, 12);
        QVERIFY(none);
        QCOMPARE(none->code, 3);
        // names that point to themselves, forwards, or in a circle
        for (const char *trap : {"c038", "c0ff", "ffff", "c03ac038", "0161c038"}) {
            const QByteArray words = hex(trap);
            const auto trapped = Ask::answer(hex("000984000001000100000000") + question.sliced(12) + hex("c00c000c00010000003c00") + char(words.size()) + words, 9, name, 12);
            QVERIFY(!trapped || trapped->name.isEmpty());
        }
    }

    void windows()
    {
        const QByteArray head = hex("0007840000000001000000000000210001000000000000");
        const auto line = [](const QByteArray &name, char kind, char flags) { return name.leftJustified(15, ' ') + kind + flags + '\0'; };
        QCOMPARE(Ask::windowsName(head + '\x02' + line("WORKGROUP", 0, char(0x84)) + line("BOX", 0, 4), 7), "BOX"_ba);
        QVERIFY(!Ask::windowsName(head + '\x02' + line("BOX", 0, 4), 8));
        QVERIFY(!Ask::windowsName(head + '\xff' + line("WORKGROUP", 0, char(0x84)), 7)); // says more than it has
        QVERIFY(!Ask::windowsName(head, 7));
    }

    // Anything at all: it must end, and stay within the packet (ASan sees the rest)
    void anything()
    {
        QRandomGenerator dice(25);
        const auto name = Ask::backwards(Lamp);
        const QByteArray question = Ask::dns(9, name, 12, false);
        const QList<QByteArray> seeds{hex("000984000001000100000000") + question.sliced(12) + hex("c00c000c00010000003c0006046c616d7000"), hex("000984000000000100000000") + question.sliced(12, question.size() - 16) + hex("000c00010000003c0006046c616d7000"), hex("0009840000000001000000000000210001000000000000") + "\x02WORKGROUP      \0\x84\0BOX            \0\4\0"_ba};
        for (int i = 0; i < 300'000; ++i) {
            QByteArray packet = seeds[i % seeds.size()];
            for (int changes = 1 + dice.bounded(6); changes > 0; --changes)
                switch (dice.bounded(4)) {
                case 0: packet[dice.bounded(packet.size())] = char(dice.bounded(256)); break;
                case 1: packet.truncate(1 + dice.bounded(packet.size())); break;
                case 2: packet.insert(dice.bounded(packet.size()), char(dice.bounded(2) ? 0xc0 : dice.bounded(256))); break;
                default: packet += packet.first(dice.bounded(packet.size())); break;
                }
            if (const auto answer = Ask::answer(packet, 9, name, 12))
                QVERIFY(answer->name.join('.').size() <= 254);
            if (const auto windows = Ask::windowsName(packet, 9))
                QVERIFY(windows->size() <= 15);
        }
    }

    void text()
    {
        QCOMPARE(Text::name("lamp", 20), u"lamp"_s);
        QCOMPARE(Text::name("a\x1b[2J\n\x7f", 20), u"a\u241b[2J\u240a\u2421"_s);
        QCOMPARE(Text::name("\xe2\x80\xaegpj.exe", 40), u"<U+202E>gpj.exe"_s);
        QCOMPARE(Text::name("\xff\xfe", 20), u"\ufffd\ufffd"_s);
        QCOMPARE(Text::name(QByteArray(5000, 'x'), 20).size(), 21);
        QCOMPARE(Text::name("\xf0\x9f\x92\xa1\xf0\x9f\x92\xa1", 3), u"\U0001f4a1…"_s); // not half of a sign
    }

    void addresses()
    {
        QCOMPARE(Ip::parse(u"::ffff:192.0.2.1"_s), Ip::parse(u"192.0.2.1"_s));
        QVERIFY(Ip::parse(u"127.4.5.6"_s).loopback() && Ip::parse(u"::1"_s).loopback());
        QVERIFY(Ip::parse(u"no"_s).any() && Ip::parse(u"192.168.5.0/24"_s).any());
        QVERIFY(Ip::parse(u"192.168.77.20"_s).within(Ip::parse(u"192.168.77.1"_s), 27));
        QVERIFY(!Ip::parse(u"192.168.77.33"_s).within(Ip::parse(u"192.168.77.1"_s), 27));
        QVERIFY(!Ip::parse(u"2001:db8::1"_s).within(Ip::parse(u"192.168.77.1"_s), 0));
        QVERIFY(Ip::parse(u"2001:db8::1"_s).within(Ip::parse(u"2001:db8:0:1::"_s), 63));
    }

    void ranges()
    {
        Network home;
        home.ether = true;
        home.own = Ip::parse(u"10.20.30.41"_s);
        home.prefix = 24;
        QCOMPARE(home.last() - home.first() + 1, 254u);
        QVERIFY(home.holds(Ip::parse(u"10.20.30.1"_s)) && !home.holds(home.own) && !home.holds(Ip::parse(u"10.20.30.255"_s)) && !home.holds(Ip::parse(u"10.20.31.1"_s)));
        for (int prefix = 8; prefix <= 30; ++prefix) {
            home.prefix = prefix;
            QVERIFY(home.refused().isEmpty());
            QVERIFY(home.last() - home.first() + 1 <= quint32(Network::Widest));
            QVERIFY(home.first() <= home.own.number() && home.own.number() <= home.last());
        }
        for (const QString &foreign : {u"8.8.8.8"_s, u"172.32.0.1"_s, u"192.169.0.1"_s, u"100.64.0.1"_s, u"169.254.1.1"_s, u"11.0.0.1"_s}) {
            home.own = Ip::parse(foreign);
            home.prefix = 24;
            QVERIFY2(!home.refused().isEmpty(), foreign.toLatin1());
        }
    }

    void makers()
    {
        QVERIFY(Maker::shuffled(hex("da0000000021")) && !Maker::shuffled(hex("b827eb000001")));
        QCOMPARE(Maker::of(hex("da0000000021")), QString());
        QCOMPARE(Maker::of("short"), QString());
        if (Maker::of(hex("b827eb000001")).isEmpty())
            QSKIP("the list of makers of systemd isn't here");
        QVERIFY(Maker::of(hex("b827eb000001")).contains(u"Raspberry"_s));
    }

    void book()
    {
        QVERIFY(Book::change([](Book &book) { book.networks << Book::Network{u"k"_s, u"Home"_s, true, {{u"b8:27:eb:00:00:01"_s, u"Router"_s, {}, u"192.168.77.1"_s, 1, 1}}}; }));
        const Book good = Book::read();
        QCOMPARE(good.networks[0].devices[0].given, u"Router"_s);
        QVERIFY(good.watched());
        // two at a time lose nothing
        QList<QThread *> threads;
        for (int i = 0; i < 8; ++i)
            threads << QThread::create([i] {
                for (int j = 0; j < 10; ++j)
                    Book::change([&](Book &book) { book.networks[0].meet({u"b8:27:eb:00:%1:%2"_s.arg(i, 2, 10, QChar(u'0')).arg(j + 10), {}, {}, {}, 2, 2}); });
            });
        for (auto *thread : std::as_const(threads))
            thread->start();
        for (auto *thread : std::as_const(threads))
            QVERIFY(thread->wait(20000));
        qDeleteAll(threads);
        QCOMPARE(Book::read().networks[0].devices.size(), 81);

        // a broken one isn't replaced
        QFile file(Book::path());
        QVERIFY(file.open(QIODevice::WriteOnly) && file.write("{\"networks\": [") > 0);
        file.close();
        QVERIFY(Book::read().broken);
        QVERIFY(!Book::change([](Book &book) { book.networks.clear(); }));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), "{\"networks\": ["_ba);
    }

    void fullBook()
    {
        Book::Network network{u"k"_s, {}, false, {}};
        network.meet({u"given"_s, u"Mine"_s, {}, {}, 0, 0});
        for (int i = 1; i <= Book::MostDevices + 10; ++i)
            QVERIFY(network.meet({QString::number(i), {}, {}, {}, i, i}));
        QCOMPARE(network.devices.size(), Book::MostDevices);
        QVERIFY(network.find(u"given"_s)); // the oldest, but it has a name
        QVERIFY(!network.find(u"1"_s));
    }
};

QTEST_GUILESS_MAIN(TestAsking)
#include "tst_asking.moc"
