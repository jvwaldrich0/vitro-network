// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QColor>
#include <QQuickPaintedItem>
#include <QtQmlIntegration/qqmlintegration.h>

// One or two lines of numbers over time, the newest at the right. It is painted only when there are
// new ones: a line that slides without stopping would cost more than all that is measured.
class Graph : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QList<qreal> values MEMBER m_values NOTIFY changed)
    Q_PROPERTY(QList<qreal> others MEMBER m_others NOTIFY changed)
    Q_PROPERTY(qreal most MEMBER m_most NOTIFY changed) // what the top is; 0 follows the numbers
    Q_PROPERTY(qreal least MEMBER m_least NOTIFY changed) // but not below this
    Q_PROPERTY(int span MEMBER m_span NOTIFY changed) // how many fit
    Q_PROPERTY(QColor tint MEMBER m_tint NOTIFY changed)
    Q_PROPERTY(QColor other MEMBER m_other NOTIFY changed)
    Q_PROPERTY(QColor grid MEMBER m_grid NOTIFY changed)
    Q_PROPERTY(qreal peak READ peak NOTIFY changed)
    Q_PROPERTY(int pointed MEMBER m_pointed NOTIFY changed) // which one is under the mouse, from the end

public:
    explicit Graph(QQuickItem *parent = nullptr);
    void paint(QPainter *painter) override;
    qreal peak() const;

Q_SIGNALS:
    void changed();

private:
    void line(QPainter *painter, const QList<qreal> &values, const QColor &color, bool fill) const;

    QList<qreal> m_values, m_others;
    qreal m_most = 0, m_least = 1;
    int m_span = 60, m_pointed = -1;
    QColor m_tint, m_other, m_grid;
};
