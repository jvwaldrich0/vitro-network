// SPDX-License-Identifier: GPL-3.0-or-later
#include "desk.h"
#include "text.h"

#include <QClipboard>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDateTime>
#include <QGuiApplication>
#include <QLocale>
#include <QProcess>
#include <QtConcurrentRun>
#include <algorithm>

using namespace Qt::StringLiterals;

Probe::Around Desk::around;

void Reader::read(const Traffic::Want &want, bool fresh)
{
    if (fresh)
        m_traffic.read(m_clock.elapsed());
    Q_EMIT done(m_traffic.view(want));
}

Desk::Desk(QObject *parent)
    : QObject(parent)
    , m_reader(new Reader)
{
    qRegisterMetaType<Traffic::View>();
    m_reader->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_reader, &QObject::deleteLater);
    connect(m_reader, &Reader::done, this, &Desk::take);
    connect(&m_timer, &QTimer::timeout, this, [this] { step(); });
    m_timer.setInterval(1000);
    m_thread.start(QThread::LowPriority);
    m_pool.setMaxThreadCount(4);
}

Desk::~Desk()
{
    stop();
    m_pool.waitForDone();
    m_thread.quit();
    m_thread.wait();
}

void Desk::step(bool fresh)
{
    if (m_busy) { // don't pile up
        m_again = m_again || !fresh;
        return;
    }
    m_busy = true;
    const Traffic::Want want{m_page, m_opened, m_words, m_sort, m_down, m_inside};
    QMetaObject::invokeMethod(m_reader, [reader = m_reader, want, fresh] { reader->read(want, fresh); });
}

void Desk::take(const Traffic::View &view)
{
    m_busy = false;
    m_view = view;
    if (m_page == u"traffic"_s) {
        m_programs.set(view.programs);
        m_connections.set(view.connections);
    } else if (m_page == u"ports"_s) {
        m_doors.set(view.doors);
    }
    Q_EMIT read();
    if (std::exchange(m_again, false))
        step(false);
}

void Desk::setWatched(bool watched)
{
    if (watched == m_watched)
        return;
    m_watched = watched;
    if (watched) {
        step(); // the first one has nothing to compare with
        QTimer::singleShot(300, this, [this] {
            if (m_watched) {
                step();
                m_timer.start();
            }
        });
    } else {
        m_timer.stop();
    }
    Q_EMIT changed();
}

void Desk::setPage(const QString &page)
{
    if (page == m_page)
        return;
    m_page = page;
    m_words.clear();
    Q_EMIT changed();
    step(false);
}

void Desk::setOpened(const QString &key)
{
    if (key == m_opened)
        return;
    m_opened = key;
    Q_EMIT changed();
    step(false);
}

void Desk::setWords(const QString &words)
{
    if (words == m_words)
        return;
    m_words = words.left(100);
    Q_EMIT changed();
    step(false);
}

void Desk::setInside(bool inside)
{
    if (inside == m_inside)
        return;
    m_inside = inside;
    Q_EMIT changed();
    step(false);
}

void Desk::sortBy(const QString &column)
{
    m_down = m_sort == column ? !m_down : column != u"name"_s;
    m_sort = column;
    Q_EMIT changed();
    step(false);
}

void Desk::askName(const QString &text)
{
    const Ip ip = Ip::parse(text);
    if (ip.any() || ip.loopback() || m_names.contains(text) || m_names.size() > 5000)
        return;
    m_names[text] = u"…"_s;
    Q_EMIT namesChanged();
    QtConcurrent::run(&m_pool, [ip, resolver = around.resolver] {
        QString trouble;
        const QString name = Probe::nameOf(ip, &trouble, resolver);
        return std::pair(name, trouble);
    }).then(this, [this, text](const std::pair<QString, QString> &answer) {
        if (!answer.second.isEmpty()) {
            m_names.remove(text);
            Q_EMIT said(u"names"_s);
        } else {
            m_names[text] = answer.first;
        }
        Q_EMIT namesChanged();
    });
}

void Desk::copy(const QString &text) const { QGuiApplication::clipboard()->setText(text); }

QString Desk::when(double at) const
{
    const auto time = QDateTime::fromMSecsSinceEpoch(qint64(at));
    if (time.date() == QDate::currentDate())
        return tr("today, %1").arg(QLocale().toString(time.time(), QLocale::ShortFormat));
    if (time.date() == QDate::currentDate().addDays(-1))
        return tr("yesterday, %1").arg(QLocale().toString(time.time(), QLocale::ShortFormat));
    return QLocale().toString(time.date(), QLocale::ShortFormat);
}

// networks and devices

void Desk::readNetworks()
{
    const int turn = ++m_reading;
    QtConcurrent::run(&m_pool, [] { return std::pair(Network::all(), Book::read()); }).then(this, [this, turn](const std::pair<QList<Network>, Book> &read) {
        if (turn != m_reading)
            return;
        const auto before = network() ? *network() : Network();
        m_networks = read.first;
        m_book = read.second;
        const auto it = std::ranges::find_if(m_networks, [&](const Network &n) { return before.link && n.link == before.link && n.own == before.own; });
        // by itself only hardware: never a tunnel, or the network of containers
        m_chosen = it != m_networks.end() ? int(it - m_networks.begin()) : !m_networks.isEmpty() && m_networks.constFirst().hardware() && m_networks.constFirst().refused().isEmpty() ? 0 : -1;
        m_known = true;
        Q_EMIT networksChanged();
        list();
    });
}

QVariantList Desk::networks() const
{
    QVariantList out;
    for (const Network &n : m_networks) {
        const auto *mine = m_book.find(n.key());
        out << QVariantMap{{u"name"_s, n.label.isEmpty() ? n.interface : n.label}, {u"interface"_s, n.interface}, {u"kind"_s, QString::fromLatin1(n.kind)}, {u"hardware"_s, n.hardware()}, {u"own"_s, n.own.text()}, {u"range"_s, n.range()}, {u"gateway"_s, n.gateway.any() ? QString() : n.gateway.text()}, {u"wifi"_s, n.wifi}, {u"open"_s, n.open}, {u"refused"_s, n.refused()}, {u"cut"_s, n.refused().isEmpty() && n.cut()}, {u"count"_s, n.refused().isEmpty() ? int(n.last() - n.first()) : 0}, {u"mine"_s, mine != nullptr}, {u"watch"_s, mine && mine->watch}, {u"sure"_s, !n.key().isEmpty()}};
    }
    return out;
}

void Desk::choose(int which)
{
    if (which < 0 || which >= m_networks.size() || which == m_chosen || !m_work.isEmpty())
        return;
    m_chosen = which;
    Q_EMIT networksChanged();
    list();
}

bool Desk::change(const std::function<void(Book &)> &how)
{
    const bool good = Book::change(how);
    m_book = Book::read();
    if (!good)
        Q_EMIT said(u"book"_s);
    Q_EMIT networksChanged();
    list();
    return good;
}

// The devices of the last look, and those that are remembered of this network
void Desk::list()
{
    QVariantList out;
    const Network *here = network();
    if (!here) {
        m_devices.set({});
        return;
    }
    const auto *book = m_book.find(here->key());
    const bool looked = m_lookedIn.link == here->link && m_lookedIn.own == here->own && m_lookedIn.gatewayMac == here->gatewayMac;
    if (!looked && !m_found.isEmpty()) {
        m_found.clear();
        m_last.clear();
        m_ports.clear();
        Q_EMIT foundChanged();
        Q_EMIT portsChanged();
    }
    struct Line {
        QVariantMap map;
        std::tuple<int, bool, quint32, QString> rank;
    };
    QList<Line> lines;
    QSet<QString> there;
    const auto add = [&](const QString &mac, const QStringList &ips, const QString &host, const Book::Device *known, bool now, double delay) {
        const QByteArray bytes = QByteArray::fromHex(mac.toLatin1());
        const bool router = !here->gatewayMac.isEmpty() && bytes == here->gatewayMac;
        const QString maker = Maker::of(bytes), given = known ? known->given : QString(), ip = ips.value(0);
        const QVariantMap map{{u"key"_s, mac}, {u"mac"_s, mac}, {u"ip"_s, ip}, {u"ips"_s, ips}, {u"given"_s, given}, {u"host"_s, host}, {u"maker"_s, maker}, {u"shuffled"_s, Maker::shuffled(bytes)}, {u"router"_s, router}, {u"now"_s, now}, {u"delay"_s, delay}, {u"new"_s, m_new.value(bytes)}, {u"first"_s, known ? double(known->first) : 0.0}, {u"last"_s, known ? double(known->last) : 0.0}, {u"self"_s, false}};
        lines.append({map, {!now, !router, Ip::parse(ip).number(), mac}});
        there.insert(mac);
    };
    if (looked)
        for (const auto &device : std::as_const(m_last)) {
            QStringList ips;
            for (const Ip &ip : device.ips)
                ips << ip.text();
            const QString mac = Maker::text(device.mac);
            const auto *known = book ? book->find(mac) : nullptr;
            add(mac, ips, !device.host.isEmpty() ? device.host : known ? known->host : QString(), known, true, device.delay);
        }
    if (book)
        for (const auto &device : book->devices)
            if (!there.contains(device.mac))
                add(device.mac, {device.ip}, device.host, &device, false, -1);
    std::ranges::sort(lines, {}, &Line::rank);
    if (looked && !m_last.isEmpty())
        out << QVariantMap{{u"key"_s, u"self"_s}, {u"self"_s, true}, {u"ip"_s, here->own.text()}, {u"ips"_s, QStringList{here->own.text()}}, {u"now"_s, true}, {u"host"_s, QSysInfo::machineHostName()}, {u"delay"_s, -1.0}, {u"given"_s, QString()}, {u"maker"_s, QString()}, {u"mac"_s, QString()}, {u"router"_s, false}, {u"new"_s, false}, {u"shuffled"_s, false}};
    for (const Line &line : std::as_const(lines))
        out << line.map;
    m_devices.set(out);
}

void Desk::begin(const QString &work)
{
    m_work = work;
    m_progress = 0;
    m_stop = std::make_shared<Probe::Stop>(false);
    Q_EMIT workChanged();
    Q_EMIT progressed();
}

void Desk::end()
{
    m_work.clear();
    Q_EMIT workChanged();
}

void Desk::stop()
{
    if (m_stop)
        *m_stop = true;
}

void Desk::look(bool mine)
{
    const Network *here = network();
    if (!here || !m_work.isEmpty())
        return;
    begin(u"devices"_s);
    m_ports.clear();
    Q_EMIT portsChanged();
    const auto step = [this](double part) { QMetaObject::invokeMethod(this, [this, part] { m_progress = part; Q_EMIT progressed(); }); };
    QtConcurrent::run(&m_pool, [network = *here, stop = m_stop, step] {
        auto found = Probe::devices(network, *stop, step);
        // the way out has an address of hardware by now
        const auto all = Network::all();
        const auto it = std::ranges::find_if(all, [&](const Network &n) { return n.link == network.link && n.own == network.own && n.gateway == network.gateway; });
        return std::pair(found, it == all.cend() ? network : *it);
    }).then(this, [this, mine](const std::pair<Probe::Found, Network> &answer) {
        const auto &[found, now] = answer;
        end();
        m_found = {{u"trouble"_s, found.trouble}, {u"asked"_s, found.asked}, {u"at"_s, double(QDateTime::currentMSecsSinceEpoch())}};
        const bool moved = found.trouble == u"moved"_s;
        m_last = moved ? QList<Probe::Device>() : found.devices;
        m_lookedIn = now;
        for (Network &network : m_networks)
            if (network.link == now.link && network.own == now.own)
                network = now;
        m_new.clear();
        const QString key = now.key();
        const auto *known = m_book.find(key);
        if (!moved && !key.isEmpty() && (known || mine)) {
            const bool first = !known || known->devices.isEmpty();
            const qint64 time = QDateTime::currentMSecsSinceEpoch();
            change([&](Book &book) {
                if (!book.find(key))
                    book.networks << Book::Network{key, now.label.isEmpty() ? now.interface : now.label, false, {}};
                auto *network = book.find(key);
                for (const auto &device : found.devices)
                    if (network->meet({Maker::text(device.mac), {}, device.host, device.ips.constFirst().text(), time, time}) && !first)
                        m_new.insert(device.mac, true);
            });
        } else if (mine && !moved && found.trouble.isEmpty()) {
            Q_EMIT said(u"unsure"_s);
        }
        Q_EMIT networksChanged();
        Q_EMIT foundChanged();
        list();
    });
}

void Desk::tryPorts(const QString &mac)
{
    const Network *here = network();
    if (!here || !m_work.isEmpty() || !(m_lookedIn.link == here->link && m_lookedIn.own == here->own))
        return;
    const QByteArray bytes = QByteArray::fromHex(mac.toLatin1());
    const auto device = std::ranges::find(m_last, bytes, &Probe::Device::mac); // only one that was found just now
    if (device == m_last.cend())
        return;
    begin(u"ports"_s);
    const auto step = [this](double part) { QMetaObject::invokeMethod(this, [this, part] { m_progress = part; Q_EMIT progressed(); }); };
    QtConcurrent::run(&m_pool, [network = *here, bytes, ip = device->ips.constFirst(), stop = m_stop, step] { return Probe::ports(network, bytes, ip, *stop, step); }).then(this, [this, mac](const Probe::Ports &answer) {
        static const QHash<int, QString> products{{1400, u"Sonos"_s}, {5353, u"mDNS"_s}, {7000, u"AirPlay"_s}, {7100, u"AirPlay"_s}, {8008, u"Chromecast"_s}, {8009, u"Chromecast"_s}, {8060, u"Roku"_s}, {8096, u"Jellyfin"_s}, {8123, u"Home Assistant"_s}, {9100, u"JetDirect"_s}, {11434, u"Ollama"_s}, {32400, u"Plex"_s}, {62078, u"iPhone, iPad"_s}, {2375, u"Docker"_s}, {6443, u"Kubernetes"_s}, {5000, u"UPnP, AirPlay"_s}, {8000, u"HTTP"_s}, {8080, u"HTTP"_s}, {8443, u"HTTPS"_s}, {27017, u"MongoDB"_s}, {5555, u"adb (Android)"_s}, {3000, u"HTTP"_s}, {9000, u"HTTP"_s}, {9090, u"HTTP"_s}, {5201, u"iperf3"_s}};
        end();
        QVariantList open;
        int closed = 0, silent = 0;
        for (const auto &port : answer.ports) {
            if (port.state == Probe::Port::Open)
                open << QVariantMap{{u"port"_s, port.number}, {u"service"_s, products.contains(port.number) ? products[port.number] : Traffic::service(port.number, false)}};
            else
                ++(port.state == Probe::Port::Closed ? closed : silent);
        }
        m_ports[mac] = QVariantMap{{u"trouble"_s, answer.trouble}, {u"open"_s, open}, {u"closed"_s, closed}, {u"silent"_s, silent}, {u"tried"_s, answer.ports.size()}};
        Q_EMIT portsChanged();
    });
}

void Desk::measure()
{
    if (!m_work.isEmpty())
        return;
    begin(u"quality"_s);
    const auto step = [this](double part) { QMetaObject::invokeMethod(this, [this, part] { m_progress = part; Q_EMIT progressed(); }); };
    QtConcurrent::run(&m_pool, [stop = m_stop, step, how = around] { return Probe::quality(*stop, step, how); }).then(this, [this](const Probe::Quality &q) {
        end();
        const auto pings = [](const Probe::Pings &p) { return QVariantMap{{u"ip"_s, p.ip.any() ? QString() : p.ip.text()}, {u"sent"_s, p.sent}, {u"came"_s, p.came}, {u"least"_s, p.least}, {u"middle"_s, p.middle}, {u"most"_s, p.most}, {u"jitter"_s, p.jitter}}; };
        if (q.trouble != u"stopped"_s)
            m_quality = {{u"trouble"_s, q.trouble}, {u"at"_s, double(QDateTime::currentMSecsSinceEpoch())}, {u"gateway"_s, pings(q.gateway)}, {u"world"_s, pings(q.world)}, {u"server"_s, q.server.any() ? QString() : q.server.text()}, {u"local"_s, q.server.loopback()}, {u"asked"_s, q.asked}, {u"answered"_s, q.answered}, {u"firstName"_s, q.firstName}, {u"name"_s, q.name}};
        Q_EMIT qualityChanged();
    });
}

void Desk::rename(const QString &mac, const QString &name)
{
    const Network *here = network();
    if (!here)
        return;
    change([&](Book &book) {
        if (auto *network = book.find(here->key()))
            if (auto *device = network->find(mac))
                device->given = Text::name(name.trimmed().toUtf8(), 60);
    });
}

void Desk::forget()
{
    const Network *here = network();
    if (!here || !m_work.isEmpty())
        return;
    const QString key = here->key();
    change([&](Book &book) { book.networks.removeIf([&](const auto &n) { return n.key == key; }); });
}

void Desk::seen()
{
    auto call = QDBusMessage::createMethodCall(QStringLiteral(APP_ID), u"/Network"_s, QStringLiteral(APP_ID), u"Seen"_s);
    call.setAutoStartService(false);
    QDBusConnection::sessionBus().send(call);
}

void Desk::setWatch(bool on)
{
    const Network *here = network();
    if (!here)
        return;
    const QString key = here->key();
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const auto there = Kernel::neighbours(here->link); // who talks already isn't new
    const bool good = change([&](Book &book) {
        auto *network = book.find(key);
        if (!network)
            return;
        network->watch = on;
        for (const auto &neighbour : there)
            if (on && here->holds(neighbour.ip))
                network->meet({Maker::text(neighbour.mac), {}, {}, neighbour.ip.text(), now, now});
    });
    if (!good)
        return;
    // the service ends by itself when nothing is left to watch
    const bool any = m_book.watched();
    auto *run = new QProcess(this);
    connect(run, &QProcess::finished, this, [this, run, any](int code) {
        run->deleteLater();
        if (code && any)
            Q_EMIT said(u"service"_s);
    });
    connect(run, &QProcess::errorOccurred, this, [this, run, any](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart)
            return;
        run->deleteLater();
        if (any)
            Q_EMIT said(u"service"_s);
    });
    run->start(u"systemctl"_s, {u"--user"_s, any ? u"enable"_s : u"disable"_s, u"--now"_s, u"vitro-network.service"_s});
}
