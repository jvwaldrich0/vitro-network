// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "book.h"
#include "network.h"

#include <QFileSystemWatcher>
#include <QHash>
#include <QObject>
#include <QTimer>
#include <memory>

class QSocketNotifier;

// Says when a device that was never seen talks to this computer, in the networks that the person chose. It only listens to
// what the kernel notes anyway in its table of neighbours. It sends nothing, so it can't know of a device that never
// says a word to this computer.
class Watch : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "io.github.jvwaldrich0.VitroNetwork")

public:
    struct Pace { // milliseconds; only a test is in more of a hurry
        int gather = 3000, between = 10 * 60'000, settle = 1500;
        qint64 shuffled = 24 * 3600'000;
    };
    explicit Watch(QObject *parent = nullptr);
    Watch(const Pace &pace, QObject *parent);
    ~Watch() override;
    bool claim(); // the name on the bus
    bool start(); // false: the kernel doesn't tell
    static QString title(int count);
    static QString describe(const Book::Device &device, bool shuffled);

public Q_SLOTS:
    Q_SCRIPTABLE QString State() const;
    Q_SCRIPTABLE void Seen();
    Q_SCRIPTABLE void Open(const QString &page);

Q_SIGNALS:
    Q_SCRIPTABLE void Changed();
    void idle(); // no network is watched any more

private Q_SLOTS:
    void acted(uint number, const QString &action);
    void closed(uint number, uint reason);

private:
    friend class TestWatch;
    void hear();
    void look(); // which networks is it in now
    void meet(const QList<Kernel::Neighbour> &neighbours);
    void gather();
    void notify();

    Pace m_pace;
    int m_fd = -1;
    std::unique_ptr<QSocketNotifier> m_notifier;
    QFileSystemWatcher m_files;
    QTimer m_settle, m_gather, m_between;
    QList<Network> m_networks; // that are watched
    QHash<QString, QHash<QString, qint64>> m_known; // key of the network, address of hardware: when it was written last
    QHash<QString, QHash<QString, Book::Device>> m_met;
    QList<Book::Device> m_waiting, m_fresh;
    qint64 m_lastShuffled = 0;
    uint m_shown = 0;
};
