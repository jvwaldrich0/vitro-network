// SPDX-License-Identifier: GPL-3.0-or-later
#include "graph.h"

#include <QPainter>
#include <QPainterPath>
#include <cmath>

Graph::Graph(QQuickItem *parent)
    : QQuickPaintedItem(parent)
{
    setAntialiasing(true);
    connect(this, &Graph::changed, this, [this] { update(); });
}

qreal Graph::peak() const
{
    if (m_most > 0)
        return m_most;
    qreal top = m_least;
    for (const auto *list : {&m_values, &m_others})
        for (const qreal value : *list)
            if (value > top) // never true for a hole
                top = value;
    return top * 1.12;
}

void Graph::line(QPainter *painter, const QList<qreal> &values, const QColor &color, bool fill) const
{
    const qreal w = width(), h = height() - 2, step = w / (m_span - 1), most = peak();
    const auto point = [&](qsizetype i) { return QPointF(w - (values.size() - 1 - i) * step, 1 + h - h * qBound(0.0, values[i] / most, 1.0)); };
    for (qsizetype from = 0; from < values.size(); ++from) {
        if (std::isnan(values[from]))
            continue;
        qsizetype to = from;
        QPainterPath path(point(from));
        for (; to + 1 < values.size() && !std::isnan(values[to + 1]); ++to) {
            const QPointF a = point(to), b = point(to + 1); // level at each number, so it never goes past one
            path.cubicTo({(a.x() + b.x()) / 2, a.y()}, {(a.x() + b.x()) / 2, b.y()}, b);
        }
        if (fill) {
            QPainterPath area = path;
            area.lineTo(point(to).x(), h + 2);
            area.lineTo(point(from).x(), h + 2);
            QLinearGradient shade(0, 0, 0, h);
            QColor strong = color, weak = color;
            strong.setAlphaF(0.34f);
            weak.setAlphaF(0.03f);
            shade.setColorAt(0, strong);
            shade.setColorAt(1, weak);
            painter->fillPath(area, shade);
        }
        painter->strokePath(path, QPen(color, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        from = to;
    }
}

void Graph::paint(QPainter *painter)
{
    if (width() < 4 || height() < 4)
        return;
    painter->setRenderHint(QPainter::Antialiasing);
    if (m_grid.alpha()) {
        painter->setPen(QPen(m_grid, 1));
        for (int i = 0; i < 3; ++i) {
            const qreal y = std::round((height() - 1) * i / 2) + 0.5;
            painter->drawLine(QPointF(0, y), QPointF(width(), y));
        }
    }
    line(painter, m_others, m_other, false);
    line(painter, m_values, m_tint, true);
    if (m_pointed >= 0 && m_pointed < m_values.size()) {
        const qreal x = width() - m_pointed * width() / (m_span - 1);
        painter->setPen(QPen(m_tint, 1, Qt::DotLine));
        painter->drawLine(QPointF(x, 0), QPointF(x, height()));
    }
}
