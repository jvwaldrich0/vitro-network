// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QObject>
#include <QPointer>
#include <QWindow>
#include <QtQmlIntegration/qqmlintegration.h>

// Whether somebody can see the window: it isn't minimized, hidden, in another desktop or behind the
// screen locker.
class Eye : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QWindow *window READ window WRITE setWindow NOTIFY windowChanged)
    Q_PROPERTY(bool open READ open NOTIFY openChanged)

public:
    explicit Eye(QObject *parent = nullptr);
    QWindow *window() const { return m_window; }
    void setWindow(QWindow *window);
    bool open() const { return m_open; }
    bool eventFilter(QObject *object, QEvent *event) override;

Q_SIGNALS:
    void windowChanged();
    void openChanged();

private Q_SLOTS:
    void look();
    void locked(bool on);

private:
    QPointer<QWindow> m_window;
    bool m_open = false, m_locked = false;
};
