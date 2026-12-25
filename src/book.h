// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QJsonObject>
#include <QString>
#include <functional>

// The networks that the person called their own, and the devices seen in them. One file that only this person can read,
// written by the window and by the service, so each change is made on what is there at that moment.
class Book
{
public:
    static constexpr int MostDevices = 2000, MostNetworks = 200;
    struct Device {
        QString mac, given, host, ip; // given: the name that the person gave
        qint64 first = 0, last = 0; // milliseconds since 1970
        QJsonObject json() const;
        static Device from(const QJsonObject &json);
    };
    struct Network {
        QString key, name;
        bool watch = false;
        QList<Device> devices;
        Device *find(const QString &mac);
        const Device *find(const QString &mac) const { return const_cast<Network *>(this)->find(mac); }
        // Adds it, or notes what is new of it. True when it wasn't there.
        bool meet(const Device &seen);
    };
    QList<Network> networks;
    bool broken = false; // the file is there and can't be read: it isn't replaced

    Network *find(const QString &key);
    const Network *find(const QString &key) const { return const_cast<Book *>(this)->find(key); }
    bool watched() const;

    static QString path();
    static Book read();
    static bool change(const std::function<void(Book &)> &how); // with a lock
};
