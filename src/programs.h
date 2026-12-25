// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QHash>
#include <QSet>
#include <QString>

// Which program holds a socket. The kernel only shows that of one's own processes, in /proc.
struct Owner {
    QString key, name, icon;
    QString process; // the one inside of the program
    int pid = 0;
};

class Programs
{
public:
    void look(const QSet<quint32> &inodes); // finds those that aren't known, and forgets the ones that aren't here
    const Owner *of(quint32 inode) const;
    static Owner user(uint id); // what is known when the program isn't: whose it is
    static Owner gone(); // of a connection that has none any more
    static Owner read(int pid);

private:
    void scan(const QList<int> &pids, QSet<quint32> &wanted);

    QHash<quint32, Owner> m_known;
    QHash<quint32, int> m_missed;
    QSet<int> m_usual; // had one before: looked at first
};
