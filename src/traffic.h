// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "kernel.h"
#include "programs.h"

#include <QVariant>
#include <memory>

// What this computer talks to, by program. It reads what the kernel counted and asks nobody on the network.
class Traffic
{
public:
    static constexpr int Span = 60; // readings that are kept
    static constexpr int Most = 400; // lines of a list
    enum Where { Self, Inside, Private, Internet }; // this computer, its containers and machines, a private address, the rest

    struct Want { // what the window shows
        QString page, opened, words, sort = QStringLiteral("speed");
        bool down = true, inside = false;
    };
    struct View {
        QVariantMap now; // down, up, pastDown, pastUp, totalDown, totalUp, connections, open, whole
        QVariantList programs, connections, doors;
        QVariantMap program; // the opened one
        int hidden = 0; // connections that aren't listed
    };

    Traffic();
    void read(qint64 now); // milliseconds of a clock that never goes back
    void rest(); // nobody looks: nothing is known of the time from here on
    View view(const Want &want) const;

    static Where where(const Ip &ip, const QList<Kernel::Link> &links, const QList<Kernel::Address> &addresses);
    static QString service(int port, bool udp);

private:
    struct Flow { // a connection, for as long as it exists
        Kernel::Socket socket;
        QString program, process;
        int pid = 0;
        Where where = Internet;
        qint64 since = 0;
        double down = -1, up = -1;
        qint64 countedDown = 0, countedUp = 0; // since the window was opened
        quint32 round = 0;
        bool old = false; // was there before the window
    };
    struct Program {
        Owner owner;
        double down[2]{}, up[2]{}; // outside, and inside of this computer
        qint64 totalDown[2]{}, totalUp[2]{};
        QList<qreal> pastDown[2], pastUp[2];
        int flows[2]{}, untold[2]{}; // UDP, which the kernel doesn't count
    };
    struct Door {
        Kernel::Socket socket;
        QString program;
        QString process;
        int pid = 0;
    };
    void count(Flow &flow, const Kernel::Socket &now, double seconds);
    Program &program(const Owner &owner);
    void push(QList<qreal> &list, qreal value) const;

    Kernel::Ending m_ending;
    Programs m_programs;
    QHash<QString, Program> m_all;
    QHash<quint64, Flow> m_flows;
    QList<Door> m_doors;
    QList<Kernel::Link> m_links;
    QList<Kernel::Address> m_addresses;
    QHash<Ip, Where> m_where;
    QHash<int, std::pair<quint64, quint64>> m_bytes; // of each interface
    double m_down = 0, m_up = 0;
    quint64 m_totalDown = 0, m_totalUp = 0;
    QList<qreal> m_pastDown, m_pastUp;
    qint64 m_last = -1;
    quint32 m_round = 0;
    int m_firstTemporary = 32768, m_lastTemporary = 60999;
    bool m_whole = true, m_missed = false, m_fresh = true; // nothing to compare with yet
};
