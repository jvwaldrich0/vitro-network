// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QByteArray>
#include <QString>

// Plasma starts each app in a group of systemd, named after its .desktop file.
namespace Apps
{
struct Face {
    QString name, icon;
};
// The id of the app that a process is of; "session" or "system" when it is of none
QString idOf(const QByteArray &cgroup, bool mine);
Face face(const QString &id);
bool known(const QString &id); // it is in the menu
bool terminal(const QString &id); // what runs in one isn't of it
}
