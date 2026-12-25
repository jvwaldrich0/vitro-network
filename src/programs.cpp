// SPDX-License-Identifier: GPL-3.0-or-later
#include "programs.h"
#include "apps.h"
#include "text.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <algorithm>
#include <dirent.h>
#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace Qt::StringLiterals;

static QByteArray slurp(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

Owner Programs::read(int pid)
{
    const QString folder = u"/proc/%1/"_s.arg(pid);
    Owner out;
    out.pid = pid;
    out.process = Text::name(slurp(folder + u"comm"_s).trimmed(), 40);
    // comm is cut after 15 letters, and threads and scripts change it
    const QString file = QFileInfo(QFile::symLinkTarget(folder + u"exe"_s).remove(u" (deleted)"_s)).fileName();
    if (!file.isEmpty() && (out.process.isEmpty() || file.startsWith(out.process)))
        out.process = Text::name(file.toUtf8(), 40);
    QString app = Apps::idOf(slurp(folder + u"cgroup"_s), true);
    if (app == u"session"_s || Apps::terminal(app)) // started by hand or by a service: is there one of its name?
        app = !out.process.contains(u'/') && Apps::known(out.process) ? out.process : QString();
    if (!app.isEmpty()) {
        const Apps::Face face = Apps::face(app);
        out.key = u"app:"_s + app;
        out.name = face.name;
        out.icon = face.icon;
    } else {
        out.name = out.process.isEmpty() ? QString::number(pid) : out.process;
        out.key = u"run:"_s + out.name;
    }
    return out;
}

Owner Programs::user(uint id)
{
    static QHash<uint, QString> known;
    auto name = known.constFind(id);
    if (name == known.cend()) {
        const passwd *entry = getpwuid(id);
        name = known.insert(id, entry ? Text::name(entry->pw_name, 40) : QString::number(id));
    }
    return {.key = (id == geteuid() ? u"mine:"_s : u"user:"_s) + *name, .name = *name, .icon = {}, .process = {}};
}

Owner Programs::gone() { return {.key = u"gone:"_s, .name = {}, .icon = {}, .process = {}}; }

const Owner *Programs::of(quint32 inode) const
{
    const auto it = m_known.constFind(inode);
    return it == m_known.cend() ? nullptr : &*it;
}

void Programs::scan(const QList<int> &pids, QSet<quint32> &wanted)
{
    const uid_t own = geteuid();
    for (const int pid : pids) {
        if (wanted.isEmpty())
            return;
        char folder[64], target[64];
        snprintf(folder, sizeof folder, "/proc/%d/fd", pid);
        struct stat info;
        if (stat(folder, &info) != 0 || info.st_uid != own)
            continue;
        DIR *files = opendir(folder);
        if (!files)
            continue;
        Owner owner;
        while (const dirent *file = readdir(files)) {
            const ssize_t length = readlinkat(dirfd(files), file->d_name, target, sizeof target - 1);
            unsigned inode = 0;
            if (length < 9)
                continue;
            target[length] = 0;
            if (sscanf(target, "socket:[%u]", &inode) != 1 || !wanted.remove(inode))
                continue;
            if (!owner.pid)
                owner = read(pid);
            m_known.insert(inode, owner);
            m_usual.insert(pid);
        }
        closedir(files);
    }
}

void Programs::look(const QSet<quint32> &inodes)
{
    m_known.removeIf([&](const auto &it) { return !inodes.contains(it.key()); });
    m_missed.removeIf([&](const auto &it) { return !inodes.contains(it.key()); });
    QSet<quint32> wanted;
    for (const quint32 inode : inodes)
        if (!m_known.contains(inode) && m_missed.value(inode) < 3) // some processes don't let themselves be looked at
            wanted.insert(inode);
    if (wanted.isEmpty())
        return;
    QList<int> all, usual;
    const QStringList names = QDir(u"/proc"_s).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Unsorted);
    for (const QString &name : names)
        if (bool good; const int pid = name.toInt(&good))
            if (good)
                (m_usual.contains(pid) ? usual : all) << pid;
    m_usual = QSet<int>(usual.cbegin(), usual.cend());
    std::ranges::sort(usual);
    std::ranges::sort(all, std::greater()); // a new socket is mostly of a new process
    scan(usual, wanted);
    scan(all, wanted);
    for (const quint32 inode : std::as_const(wanted))
        ++m_missed[inode];
}
