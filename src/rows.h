// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QAbstractListModel>
#include <QVariant>
#include <QtQmlIntegration/qqmlintegration.h>

// A list that is read again each second. The lines stay where they are and change what they say, so only the ones
// that are seen cost something.
class Rows : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by Desk")
    Q_PROPERTY(int count READ count NOTIFY counted)

public:
    using QAbstractListModel::QAbstractListModel;
    int count() const { return int(m_rows.size()); }
    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : count(); }
    QVariant data(const QModelIndex &index, int role) const override { return role == Qt::UserRole && index.isValid() ? m_rows.value(index.row()) : QVariant(); }
    QHash<int, QByteArray> roleNames() const override { return {{Qt::UserRole, "item"}}; }
    void set(const QVariantList &rows);
    const QVariantList &rows() const { return m_rows; }

    Q_INVOKABLE QVariantMap at(int row) const { return m_rows.value(row).toMap(); }
    Q_INVOKABLE int find(const QString &key) const;

Q_SIGNALS:
    void counted();

private:
    QVariantList m_rows;
};
