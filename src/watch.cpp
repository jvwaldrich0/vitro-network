// SPDX-License-Identifier: GPL-3.0-or-later
#include "watch.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDateTime>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSocketNotifier>
#include <algorithm>
#include <cerrno>
#include <linux/netlink.h>
#include <linux/rtnetlink.h>
#include <sys/socket.h>
#include <unistd.h>

using namespace Qt::StringLiterals;

namespace
{
const QString Bell = u"org.freedesktop.Notifications"_s, BellPath = u"/org/freedesktop/Notifications"_s;
constexpr int Hour = 3600'000;
bool shuffled(const Book::Device &device) { return Maker::shuffled(QByteArray::fromHex(device.mac.toLatin1())); }
}

Watch::Watch(QObject *parent)
    : Watch(Pace{}, parent)
{
}

Watch::Watch(const Pace &pace, QObject *parent)
    : QObject(parent)
    , m_pace(pace)
{
    for (auto *timer : {&m_settle, &m_gather, &m_between})
        timer->setSingleShot(true);
    m_settle.setInterval(pace.settle);
    m_gather.setInterval(pace.gather);
    m_between.setInterval(pace.between);
    connect(&m_settle, &QTimer::timeout, this, &Watch::look);
    connect(&m_gather, &QTimer::timeout, this, &Watch::gather);
    connect(&m_between, &QTimer::timeout, this, &Watch::notify);
    for (auto signal : {&QFileSystemWatcher::directoryChanged, &QFileSystemWatcher::fileChanged})
        connect(&m_files, signal, this, [this] { m_settle.start(); });
}

Watch::~Watch()
{
    if (m_fd >= 0)
        close(m_fd);
}

bool Watch::claim()
{
    auto bus = QDBusConnection::sessionBus();
    bus.connect(Bell, BellPath, Bell, u"ActionInvoked"_s, this, SLOT(acted(uint, QString)));
    bus.connect(Bell, BellPath, Bell, u"NotificationClosed"_s, this, SLOT(closed(uint, uint)));
    return bus.registerObject(u"/Network"_s, this, QDBusConnection::ExportScriptableContents) && bus.registerService(QStringLiteral(APP_ID));
}

bool Watch::start()
{
    m_fd = socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC | SOCK_NONBLOCK, NETLINK_ROUTE);
    sockaddr_nl own{};
    own.nl_family = AF_NETLINK;
    own.nl_groups = RTMGRP_NEIGH | RTMGRP_IPV4_IFADDR | RTMGRP_IPV4_ROUTE;
    if (m_fd < 0 || bind(m_fd, reinterpret_cast<sockaddr *>(&own), sizeof own) != 0)
        return false;
    m_notifier = std::make_unique<QSocketNotifier>(m_fd, QSocketNotifier::Read);
    connect(m_notifier.get(), &QSocketNotifier::activated, this, &Watch::hear);
    if (const QString folder = QFileInfo(Book::path()).path(); QFileInfo::exists(folder))
        m_files.addPath(folder);
    look();
    return true;
}

void Watch::hear()
{
    alignas(NLMSG_ALIGNTO) char in[1 << 14];
    for (int i = 0; i < 100; ++i) {
        sockaddr_nl from{};
        socklen_t size = sizeof from;
        const ssize_t got = recvfrom(m_fd, in, sizeof in, 0, reinterpret_cast<sockaddr *>(&from), &size);
        if (got < 0 && errno == ENOBUFS) { // some were lost: the table has them
            m_settle.start();
            continue;
        }
        if (got <= 0)
            return;
        if (from.nl_pid != 0)
            continue;
        int left = int(got);
        for (auto *m = reinterpret_cast<nlmsghdr *>(in); NLMSG_OK(m, left); m = NLMSG_NEXT(m, left))
            if (m->nlmsg_type != RTM_NEWNEIGH && m->nlmsg_type != RTM_DELNEIGH)
                m_settle.start(); // another address or way out: maybe another network
        meet(Kernel::readNeighbours(QByteArray::fromRawData(in, got)));
    }
}

void Watch::look()
{
    const Book book = Book::read();
    if (!book.broken && !book.watched()) {
        Q_EMIT idle();
        return;
    }
    const auto before = m_networks;
    m_networks.clear();
    m_known.clear();
    for (const Network &network : Network::all())
        if (const auto *known = book.find(network.key()); known && known->watch) {
            m_networks << network;
            auto &macs = m_known[network.key()];
            for (const auto &device : known->devices)
                macs.insert(device.mac, device.last);
        }
    if (m_networks != before)
        Q_EMIT Changed();
    meet(Kernel::neighbours());
}

void Watch::meet(const QList<Kernel::Neighbour> &neighbours)
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    for (const auto &one : neighbours) {
        bool here = false;
        for (const Network &network : std::as_const(m_networks)) {
            if (one.link != network.link || !(one.ip.six ? one.ip.linkLocal() || !one.ip.any() : network.holds(one.ip)))
                continue;
            here = true;
            const QString key = network.key(), mac = Maker::text(one.mac);
            const auto known = m_known.constFind(key)->constFind(mac);
            if (known != m_known.constFind(key)->cend() && now - *known < Hour)
                continue;
            auto &met = m_met[key];
            if (met.size() >= 500 && !met.contains(mac)) // somebody makes them up
                continue;
            Book::Device &device = met[mac];
            device.mac = mac;
            device.last = now;
            device.first = now;
            if (!one.ip.six || device.ip.isEmpty())
                device.ip = one.ip.text();
            if (!m_gather.isActive())
                m_gather.start();
        }
        // the way out answered for the first time: only now it can be said which network this is
        if (!here && !one.ip.six && !m_settle.isActive())
            for (const auto &gateway : Kernel::gateways())
                if (gateway.link == one.link && gateway.ip == one.ip && std::ranges::none_of(m_networks, [&](const Network &n) { return n.link == one.link; }))
                    m_settle.start();
    }
}

void Watch::gather()
{
    const auto met = std::exchange(m_met, {});
    QList<Book::Device> fresh;
    const bool good = Book::change([&](Book &book) {
        for (auto it = met.cbegin(); it != met.cend(); ++it) {
            auto *network = book.find(it.key());
            if (!network || !network->watch) // it was taken back meanwhile
                continue;
            for (const Book::Device &device : *it)
                if (network->meet(device))
                    fresh << device;
        }
    });
    for (auto it = met.cbegin(); it != met.cend(); ++it) // also when it can't be written: not twice
        for (const Book::Device &device : *it)
            if (const auto known = m_known.find(it.key()); known != m_known.end())
                known->insert(device.mac, device.last);
    if (!good) {
        qWarning("The list of devices can't be written");
        return;
    }
    if (fresh.isEmpty())
        return;
    std::ranges::sort(fresh, {}, &Book::Device::mac);
    m_fresh << fresh;
    if (m_fresh.size() > 50)
        m_fresh = m_fresh.last(50);
    Q_EMIT Changed();
    m_waiting << fresh;
    if (!m_between.isActive())
        notify();
}

QString Watch::title(int count) { return count == 1 ? tr("New device in your network") : tr("%n new devices in your network", "", count); }

QString Watch::describe(const Book::Device &device, bool shuffled)
{
    const QString maker = Maker::of(QByteArray::fromHex(device.mac.toLatin1()));
    return (shuffled ? tr("A phone or computer that hides its real address") : maker.isEmpty() ? tr("Of an unknown maker") : maker) + u" · "_s + device.ip;
}

void Watch::notify()
{
    auto waiting = std::exchange(m_waiting, {});
    // Phones change their address from time to time: such ones are said once a day, and listed always
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (std::ranges::any_of(waiting, shuffled)) {
        if (now - m_lastShuffled < m_pace.shuffled)
            waiting.removeIf(shuffled);
        else
            m_lastShuffled = now;
    }
    if (waiting.isEmpty())
        return;
    m_between.start();
    QStringList lines;
    bool any = false;
    for (const auto &device : std::as_const(waiting)) {
        any |= shuffled(device);
        if (lines.size() < 4)
            lines << describe(device, shuffled(device));
    }
    if (waiting.size() > lines.size())
        lines << tr("and %n more", "", int(waiting.size() - lines.size()));
    if (any)
        lines << tr("It can be one that you know, with a new address.");
    auto call = QDBusMessage::createMethodCall(Bell, BellPath, Bell, u"Notify"_s);
    const QString look = tr("Look");
    const QVariantMap hints{{u"desktop-entry"_s, QStringLiteral(APP_ID)}, {u"urgency"_s, QVariant::fromValue(uchar(1))}, {u"category"_s, u"network"_s}};
    call << u"Vitro Network"_s << 0u << QStringLiteral(APP_ID) << title(int(waiting.size())) << lines.join(u'\n').toHtmlEscaped() << QStringList{u"default"_s, look, u"look"_s, look} << hints << -1;
    auto *reply = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call, 10000), this);
    connect(reply, &QDBusPendingCallWatcher::finished, this, [this, reply] {
        const QDBusPendingReply<uint> number = *reply;
        reply->deleteLater();
        if (!number.isError())
            m_shown = number.value();
    });
}

void Watch::acted(uint number, const QString &)
{
    if (number && number == m_shown)
        Open(u"devices"_s);
}

void Watch::closed(uint number, uint)
{
    if (number == m_shown)
        m_shown = 0;
}

QString Watch::State() const
{
    QJsonArray fresh, networks;
    for (const auto &device : m_fresh)
        fresh << QJsonObject{{u"text"_s, describe(device, shuffled(device))}, {u"at"_s, device.first}};
    for (const Network &network : m_networks)
        networks << (network.label.isEmpty() ? network.interface : network.label);
    return QString::fromUtf8(QJsonDocument(QJsonObject{{u"watching"_s, networks}, {u"fresh"_s, fresh}}).toJson(QJsonDocument::Compact));
}

void Watch::Seen()
{
    if (m_fresh.isEmpty())
        return;
    m_fresh.clear();
    Q_EMIT Changed();
}

void Watch::Open(const QString &page)
{
    const QString window = QStringLiteral(APP_ID) + u".Window"_s;
    QDBusConnection::sessionBus().asyncCall(QDBusMessage::createMethodCall(window, u"/Window"_s, window, u"Show"_s) << page);
}
