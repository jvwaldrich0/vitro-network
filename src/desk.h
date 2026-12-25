// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "book.h"
#include "network.h"
#include "probe.h"
#include "rows.h"
#include "traffic.h"

#include <QElapsedTimer>
#include <QObject>
#include <QThread>
#include <QThreadPool>
#include <QTimer>
#include <QtQmlIntegration/qqmlintegration.h>

// Reads the connections in a thread of its own.
class Reader : public QObject
{
    Q_OBJECT

public:
    Reader() { m_clock.start(); }
    void read(const Traffic::Want &want, bool fresh);

Q_SIGNALS:
    void done(const Traffic::View &view);

private:
    Traffic m_traffic;
    QElapsedTimer m_clock;
};

// What the window shows and what it can ask for.
class Desk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("there is one")
    Q_PROPERTY(bool watched MEMBER m_watched WRITE setWatched NOTIFY changed) // somebody sees the window
    Q_PROPERTY(QString page MEMBER m_page WRITE setPage NOTIFY changed)
    Q_PROPERTY(QString opened MEMBER m_opened WRITE setOpened NOTIFY changed)
    Q_PROPERTY(QString words MEMBER m_words WRITE setWords NOTIFY changed)
    Q_PROPERTY(QString sort READ sort NOTIFY changed)
    Q_PROPERTY(bool down READ down NOTIFY changed)
    Q_PROPERTY(bool inside READ inside WRITE setInside NOTIFY changed)
    Q_PROPERTY(QVariantMap now READ now NOTIFY read)
    Q_PROPERTY(QVariantMap program READ program NOTIFY read)
    Q_PROPERTY(int hidden READ hidden NOTIFY read)
    Q_PROPERTY(Rows *programs READ programs CONSTANT)
    Q_PROPERTY(Rows *connections READ connections CONSTANT)
    Q_PROPERTY(Rows *doors READ doors CONSTANT)
    Q_PROPERTY(QVariantMap names READ names NOTIFY namesChanged) // address on the internet: its name, "" for none, "…" while it is asked

    Q_PROPERTY(QVariantList networks READ networks NOTIFY networksChanged)
    Q_PROPERTY(int chosen READ chosen NOTIFY networksChanged) // which of them
    Q_PROPERTY(bool known READ known NOTIFY networksChanged) // they were read
    Q_PROPERTY(bool broken READ broken NOTIFY networksChanged)
    Q_PROPERTY(Rows *devices READ devices CONSTANT)
    Q_PROPERTY(QVariantMap found READ found NOTIFY foundChanged) // about the last look: at, asked, trouble
    Q_PROPERTY(QString work READ work NOTIFY workChanged) // "", "devices", "ports" or "quality"
    Q_PROPERTY(double progress READ progress NOTIFY progressed)
    Q_PROPERTY(QVariantMap ports READ ports NOTIFY portsChanged) // by address of hardware
    Q_PROPERTY(int usual READ usual CONSTANT) // how many ports are tried
    Q_PROPERTY(QVariantMap quality READ quality NOTIFY qualityChanged)

public:
    explicit Desk(QObject *parent = nullptr);
    ~Desk() override;
    static Probe::Around around; // another one only in a test

    void setWatched(bool watched);
    void setPage(const QString &page);
    void setOpened(const QString &key);
    void setWords(const QString &words);
    void setInside(bool inside);
    QString sort() const { return m_sort; }
    bool down() const { return m_down; }
    bool inside() const { return m_inside; }
    QVariantMap now() const { return m_view.now; }
    QVariantMap program() const { return m_view.program; }
    int hidden() const { return m_view.hidden; }
    Rows *programs() { return &m_programs; }
    Rows *connections() { return &m_connections; }
    Rows *doors() { return &m_doors; }
    QVariantMap names() const { return m_names; }
    QVariantList networks() const;
    int chosen() const { return m_chosen; }
    bool known() const { return m_known; }
    bool broken() const { return m_book.broken; }
    Rows *devices() { return &m_devices; }
    QVariantMap found() const { return m_found; }
    QString work() const { return m_work; }
    double progress() const { return m_progress; }
    QVariantMap ports() const { return m_ports; }
    int usual() const { return int(Probe::usual().size()); }
    QVariantMap quality() const { return m_quality; }

    Q_INVOKABLE void sortBy(const QString &column);
    Q_INVOKABLE void askName(const QString &ip);
    Q_INVOKABLE void readNetworks();
    Q_INVOKABLE void choose(int network);
    Q_INVOKABLE void look(bool mine); // for devices, in the chosen network; mine: remember it as one of the person
    Q_INVOKABLE void tryPorts(const QString &mac);
    Q_INVOKABLE void measure();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void rename(const QString &mac, const QString &name);
    Q_INVOKABLE void forget(); // the chosen network and its devices
    Q_INVOKABLE void setWatch(bool on);
    Q_INVOKABLE void seen(); // the devices are on the screen: the service needn't point at them any more
    Q_INVOKABLE void copy(const QString &text) const;
    Q_INVOKABLE QString when(double at) const;

Q_SIGNALS:
    void changed();
    void read();
    void namesChanged();
    void networksChanged();
    void foundChanged();
    void workChanged();
    void progressed();
    void portsChanged();
    void qualityChanged();
    void said(const QString &word); // something didn't work

private:
    void step(bool fresh = true);
    void take(const Traffic::View &view);
    void begin(const QString &work);
    void end();
    void list();
    bool change(const std::function<void(Book &)> &how);
    const Network *network() const { return m_chosen >= 0 && m_chosen < m_networks.size() ? &m_networks[m_chosen] : nullptr; }

    QThread m_thread;
    Reader *m_reader;
    QTimer m_timer;
    bool m_watched = false, m_busy = false, m_again = false;
    QString m_page = QStringLiteral("traffic"), m_opened, m_words, m_sort = QStringLiteral("speed");
    bool m_down = true, m_inside = false;
    Traffic::View m_view;
    Rows m_programs, m_connections, m_doors, m_devices;
    QVariantMap m_names;

    QList<Network> m_networks;
    int m_chosen = -1, m_reading = 0;
    bool m_known = false;
    Book m_book;
    QList<Probe::Device> m_last; // of the last look
    Network m_lookedIn;
    QHash<QByteArray, bool> m_new; // that weren't in the book before the last look
    QVariantMap m_found, m_ports, m_quality;
    QString m_work;
    double m_progress = 0;
    std::shared_ptr<Probe::Stop> m_stop;
    QThreadPool m_pool;
};
