// SPDX-License-Identifier: GPL-3.0-or-later
#include "apps.h"

#include <KConfigGroup>
#include <KDesktopFile>
#include <QHash>
#include <QMutex>
#include <QRegularExpression>
#include <QStandardPaths>

using namespace Qt::StringLiterals;

namespace
{
struct Found {
    bool app = false, terminal = false;
    Apps::Face face;
};

// The .desktop file of an id, if it is something that a menu shows
Found look(const QString &id)
{
    static QMutex mutex; // the reader is in another thread
    static QHash<QString, Found> known;
    const QMutexLocker lock(&mutex);
    if (const auto it = known.constFind(id); it != known.constEnd())
        return *it;
    Found found;
    QString file = QStandardPaths::locate(QStandardPaths::ApplicationsLocation, id + u".desktop"_s);
    if (file.isEmpty())
        file = QStandardPaths::locate(QStandardPaths::GenericConfigLocation, u"autostart/"_s + id + u".desktop"_s);
    if (!file.isEmpty()) {
        const KDesktopFile desktop(file);
        found.app = !desktop.noDisplay() && !desktop.readName().isEmpty();
        found.face = {desktop.readName(), desktop.readIcon()};
        found.terminal = desktop.desktopGroup().readXdgListEntry("Categories").contains(u"TerminalEmulator"_s);
    }
    return *known.insert(id, found);
}

QString unescape(QString text)
{
    static const QRegularExpression code(u"\\\\x([0-9a-fA-F]{2})"_s);
    for (auto m = code.match(text); m.hasMatch(); m = code.match(text, m.capturedStart() + 1))
        text.replace(m.capturedStart(), m.capturedLength(), QChar(m.captured(1).toInt(nullptr, 16)));
    return text;
}
}

QString Apps::idOf(const QByteArray &cgroup, bool mine)
{
    if (!mine)
        return u"system"_s;
    static const QRegularExpression unit(u"/app-([^/]+?)(?:@[^/]*)?(?:-[0-9]+)?\\.(?:scope|service)"_s);
    const auto match = unit.match(QString::fromUtf8(cgroup));
    if (!match.hasMatch())
        return u"session"_s;
    const QString id = unescape(match.captured(1));
    if (look(id).app)
        return id;
    // launchers put their own name in front: app-<launcher>-<app>-<number>.scope
    if (const QString rest = id.section(u'-', 1); !rest.isEmpty() && look(rest).app)
        return rest;
    // an app without a menu entry, but not one that asks to be hidden
    return look(id).face.name.isEmpty() ? id : u"session"_s;
}

bool Apps::known(const QString &id) { return look(id).app; }
bool Apps::terminal(const QString &id) { return look(id).terminal; }

Apps::Face Apps::face(const QString &id)
{
    if (id == u"session"_s || id == u"system"_s)
        return {};
    const Found found = look(id);
    if (!found.face.name.isEmpty())
        return found.face;
    QString name = id.section(u'.', -1).section(u'-', id.startsWith(u"appimagekit_"_s) ? 1 : 0);
    if (!name.isEmpty())
        name[0] = name[0].toUpper();
    return {name.isEmpty() ? id : name, u"application-x-executable"_s};
}
