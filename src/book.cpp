// SPDX-License-Identifier: GPL-3.0-or-later
#include "book.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>
#include <algorithm>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace Qt::StringLiterals;

QJsonObject Book::Device::json() const { return {{u"mac"_s, mac}, {u"given"_s, given}, {u"host"_s, host}, {u"ip"_s, ip}, {u"first"_s, first}, {u"last"_s, last}}; }

Book::Device Book::Device::from(const QJsonObject &json)
{
    return {json[u"mac"_s].toString(), json[u"given"_s].toString().left(80), json[u"host"_s].toString().left(130), json[u"ip"_s].toString().left(45), qint64(json[u"first"_s].toDouble()), qint64(json[u"last"_s].toDouble())};
}

Book::Device *Book::Network::find(const QString &mac)
{
    const auto it = std::ranges::find(devices, mac, &Device::mac);
    return it == devices.end() ? nullptr : &*it;
}

bool Book::Network::meet(const Device &seen)
{
    if (Device *known = find(seen.mac)) {
        known->last = qMax(known->last, seen.last);
        if (!seen.host.isEmpty())
            known->host = seen.host;
        if (!seen.ip.isEmpty())
            known->ip = seen.ip;
        return false;
    }
    if (devices.size() >= MostDevices) { // the one without a name that wasn't seen for the longest time goes
        const auto old = std::ranges::min_element(devices, {}, [](const Device &d) { return std::pair(!d.given.isEmpty(), d.last); });
        devices.erase(old);
    }
    devices.append(seen);
    return true;
}

Book::Network *Book::find(const QString &key)
{
    const auto it = key.isEmpty() ? networks.end() : std::ranges::find(networks, key, &Network::key);
    return it == networks.end() ? nullptr : &*it;
}

bool Book::watched() const { return std::ranges::any_of(networks, &Network::watch); }

QString Book::path() { return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + u"/vitro-network/networks.json"_s; }

Book Book::read()
{
    Book out;
    QFile file(path());
    if (!file.exists())
        return out;
    QJsonParseError error{};
    const QJsonDocument document = file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll(), &error) : QJsonDocument();
    if (!document.isObject()) {
        out.broken = true;
        return out;
    }
    const QJsonArray networks = document.object()[u"networks"_s].toArray();
    for (const auto &value : networks) {
        const QJsonObject json = value.toObject();
        Network network{json[u"key"_s].toString(), json[u"name"_s].toString(), json[u"watch"_s].toBool(), {}};
        if (network.key.isEmpty())
            continue;
        const QJsonArray devices = json[u"devices"_s].toArray();
        for (const auto &device : devices)
            if (const Device one = Device::from(device.toObject()); one.mac.size() == 17)
                network.devices << one;
        out.networks << network;
    }
    return out;
}

bool Book::change(const std::function<void(Book &)> &how)
{
    const QString folder = QFileInfo(path()).path();
    if (!QDir().mkpath(folder))
        return false;
    chmod(QFile::encodeName(folder).constData(), 0700);
    const int lock = open(QFile::encodeName(folder + u"/lock"_s).constData(), O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (lock < 0)
        return false;
    bool good = flock(lock, LOCK_EX) == 0;
    Book book = read();
    good = good && !book.broken;
    if (good) {
        how(book);
        QJsonArray networks;
        for (const Network &network : std::as_const(book.networks).last(qMin<qsizetype>(MostNetworks, book.networks.size()))) {
            QJsonArray devices;
            for (const Device &device : network.devices)
                devices << device.json();
            networks << QJsonObject{{u"key"_s, network.key}, {u"name"_s, network.name}, {u"watch"_s, network.watch}, {u"devices"_s, devices}};
        }
        QSaveFile file(path());
        good = file.open(QIODevice::WriteOnly) && file.setPermissions(QFile::ReadOwner | QFile::WriteOwner) && file.write(QJsonDocument(QJsonObject{{u"networks"_s, networks}}).toJson(QJsonDocument::Compact)) > 0 && file.commit();
    }
    close(lock);
    return good;
}
