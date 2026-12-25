// SPDX-License-Identifier: GPL-3.0-or-later
#include "eye.h"

#include <KWindowInfo>
#include <KWindowSystem>
#include <KX11Extras>
#include <QDBusConnection>
#include <QEvent>
#include <QTimer>

using namespace Qt::StringLiterals;

Eye::Eye(QObject *parent)
    : QObject(parent)
{
    QDBusConnection::sessionBus().connect({}, u"/ScreenSaver"_s, u"org.freedesktop.ScreenSaver"_s, u"ActiveChanged"_s, this, SLOT(locked(bool)));
    if (KWindowSystem::isPlatformX11()) {
        connect(KX11Extras::self(), &KX11Extras::currentDesktopChanged, this, &Eye::look);
        connect(KX11Extras::self(), &KX11Extras::windowChanged, this, [this](WId id, NET::Properties what) {
            if (m_window && id == m_window->winId() && what & (NET::WMDesktop | NET::WMState))
                look();
        });
    }
}

void Eye::setWindow(QWindow *window)
{
    if (window == m_window)
        return;
    m_window = window;
    if (window) {
        window->installEventFilter(this);
        connect(window, &QWindow::visibilityChanged, this, &Eye::look);
        look();
    }
    Q_EMIT windowChanged();
}

bool Eye::eventFilter(QObject *, QEvent *event)
{
    if (event->type() == QEvent::Expose) // KWin on Wayland takes it from the windows that are covered
        QTimer::singleShot(0, this, &Eye::look);
    return false;
}

void Eye::locked(bool on)
{
    m_locked = on;
    look();
}

void Eye::look()
{
    bool open = m_window && m_window->isVisible() && !(m_window->windowStates() & Qt::WindowMinimized) && m_window->isExposed() && !m_locked;
    if (open && KWindowSystem::isPlatformX11()) {
        const KWindowInfo info(m_window->winId(), NET::WMDesktop);
        open = !info.valid() || info.desktop() <= 0 || info.isOnCurrentDesktop();
    }
    if (open == m_open)
        return;
    m_open = open;
    Q_EMIT openChanged();
}
