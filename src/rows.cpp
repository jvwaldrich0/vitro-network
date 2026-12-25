// SPDX-License-Identifier: GPL-3.0-or-later
#include "rows.h"

void Rows::set(const QVariantList &rows)
{
    const int before = count(), after = int(rows.size());
    if (after < before) {
        beginRemoveRows({}, after, before - 1);
        m_rows = rows;
        endRemoveRows();
    } else if (after > before) {
        beginInsertRows({}, before, after - 1);
        m_rows = rows;
        endInsertRows();
    } else {
        m_rows = rows;
    }
    if (const int common = qMin(before, after))
        Q_EMIT dataChanged(index(0), index(common - 1));
    Q_EMIT counted();
}

int Rows::find(const QString &key) const
{
    for (int i = 0; i < count(); ++i)
        if (m_rows[i].toMap().value(QStringLiteral("key")) == key)
            return i;
    return -1;
}
