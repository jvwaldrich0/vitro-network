// SPDX-License-Identifier: GPL-3.0-or-later
#include "network.h"
#include "text.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <algorithm>
#include <systemd/sd-hwdb.h>

using namespace Qt::StringLiterals;

static bool homely(const Ip &ip) // what a router at home, at work or of a phone gives out
{
    const quint32 n = ip.number();
    return !ip.six && (n >> 24 == 10 || n >> 20 == 0xac1 || n >> 16 == 0xc0a8);
}

QString Network::refused() const
{
    if (!ether)
        return u"tunnel"_s;
    if (!homely(own))
        return u"public"_s;
    if (prefix > 30 || prefix < 8)
        return u"alone"_s;
    return {};
}

static quint32 mask(int prefix) { return prefix <= 0 ? 0 : ~quint32(0) << (32 - prefix); }

bool Network::cut() const { return (quint64(1) << (32 - prefix)) > quint64(Widest); }
quint32 Network::first() const { return (own.number() & mask(cut() ? 24 : prefix)) + 1; }
quint32 Network::last() const { return (own.number() | ~mask(cut() ? 24 : prefix)) - 1; }
QString Network::range() const { return Ip::v4(own.number() & mask(prefix)).text() + u'/' + QString::number(prefix); }

bool Network::holds(const Ip &ip) const
{
    const quint32 n = ip.number(), net = own.number() & mask(prefix);
    return refused().isEmpty() && !ip.six && ip.within(own, prefix) && !(ip == own) && n != net && n != (net | ~mask(prefix));
}

QString Network::key() const
{
    if (gatewayMac.size() != 6)
        return {};
    // some makers of routers give the same address of hardware to all: the rest has to be the same too
    return QString::fromLatin1(gatewayMac.toHex()) + u'|' + range() + u'|' + (connection.isEmpty() ? interface : connection);
}

namespace
{
constexpr auto Nm = "org.freedesktop.NetworkManager"_L1;

QVariant ask(const QString &path, const QString &interface, const QString &property)
{
    auto call = QDBusMessage::createMethodCall(Nm, path, u"org.freedesktop.DBus.Properties"_s, u"Get"_s);
    call.setAutoStartService(false);
    call << QString(Nm + interface) << property;
    const QDBusMessage reply = QDBusConnection::systemBus().call(call, QDBus::Block, 400);
    return reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty() ? reply.arguments().constFirst().value<QDBusVariant>().variant() : QVariant();
}

void describe(Network &network)
{
    auto call = QDBusMessage::createMethodCall(Nm, u"/org/freedesktop/NetworkManager"_s, Nm, u"GetDeviceByIpIface"_s);
    call.setAutoStartService(false);
    call << network.interface;
    const QDBusMessage reply = QDBusConnection::systemBus().call(call, QDBus::Block, 400);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty())
        return;
    const QString active = ask(reply.arguments().constFirst().value<QDBusObjectPath>().path(), u".Device"_s, u"ActiveConnection"_s).value<QDBusObjectPath>().path();
    if (active.size() < 2)
        return;
    const QString of = u".Connection.Active"_s;
    network.connection = Text::name(ask(active, of, u"Uuid"_s).toString().toUtf8(), 64);
    network.label = Text::name(ask(active, of, u"Id"_s).toString().toUtf8(), 64);
    if (ask(active, of, u"Type"_s).toString() != "802-11-wireless"_L1)
        return;
    network.wifi = true;
    const QString point = ask(active, of, u"SpecificObject"_s).value<QDBusObjectPath>().path();
    const QVariant wpa = ask(point, u".AccessPoint"_s, u"WpaFlags"_s), rsn = ask(point, u".AccessPoint"_s, u"RsnFlags"_s), flags = ask(point, u".AccessPoint"_s, u"Flags"_s);
    constexpr uint Privacy = 1, Secret = 0x100 | 0x200 | 0x400 | 0x2000; // a password, or a name and a password
    const uint both = wpa.toUInt() | rsn.toUInt();
    const bool old = flags.toUInt() & Privacy && !both; // WEP
    network.open = wpa.isValid() && rsn.isValid() && flags.isValid() && !(both & Secret) && !old;
}
}

QList<Network> Network::all(bool names)
{
    const auto links = Kernel::links();
    const auto addresses = Kernel::addresses();
    const auto gateways = Kernel::gateways();
    const auto neighbours = Kernel::neighbours();
    QList<Network> out;
    for (const auto &address : addresses) {
        if (address.ip.six || address.ip.loopback() || address.ip.linkLocal())
            continue;
        const auto link = std::ranges::find(links, address.link, &Kernel::Link::index);
        if (link == links.cend() || !link->up)
            continue;
        Network one;
        one.link = link->index;
        one.interface = link->name;
        one.kind = link->kind;
        one.ether = link->ether;
        one.own = address.ip;
        one.prefix = address.prefix;
        for (const auto &gateway : gateways)
            if (gateway.link == link->index && gateway.ip.within(address.ip, address.prefix)) {
                one.gateway = gateway.ip;
                break;
            }
        for (const auto &neighbour : neighbours)
            if (!one.gateway.any() && neighbour.link == link->index && neighbour.ip == one.gateway)
                one.gatewayMac = neighbour.mac;
        if (names)
            describe(one);
        out << one;
    }
    std::ranges::stable_sort(out, {}, [&](const Network &n) {
        const auto way = std::ranges::find_if(gateways, [&](const auto &g) { return g.link == n.link && g.ip == n.gateway; });
        return std::tuple(!n.hardware(), !n.refused().isEmpty(), way - gateways.cbegin());
    });
    return out;
}

bool Network::still() const
{
    const auto now = all(false);
    return std::ranges::any_of(now, [this](const Network &n) {
        return n.link == link && n.interface == interface && n.own == own && n.prefix == prefix && n.gateway == gateway && (gatewayMac.isEmpty() || n.gatewayMac.isEmpty() || n.gatewayMac == gatewayMac);
    });
}

QString Maker::of(const QByteArray &mac)
{
    if (mac.size() != 6 || shuffled(mac))
        return {};
    static thread_local struct Base {
        sd_hwdb *db = nullptr;
        Base() { sd_hwdb_new(&db); }
        ~Base() { sd_hwdb_unref(db); }
    } base;
    const char *name = nullptr;
    if (!base.db || sd_hwdb_get(base.db, QByteArray("OUI:" + mac.toHex().toUpper()).constData(), "ID_OUI_FROM_DATABASE", &name) < 0 || !name)
        return {};
    return Text::name(name, 60);
}

bool Maker::shuffled(const QByteArray &mac) { return mac.size() == 6 && (uchar(mac[0]) & 2); }
QString Maker::text(const QByteArray &mac) { return QString::fromLatin1(mac.toHex(':')); }
