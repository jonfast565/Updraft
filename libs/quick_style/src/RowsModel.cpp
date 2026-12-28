#include "updraft/quick_style/RowsModel.h"

#include <QSet>

namespace updraft::quick_style
{

RowsModel::RowsModel(QList<QByteArray> roles, QObject* parent)
    : QAbstractListModel(parent),
      m_roles(std::move(roles))
{
    m_roles.prepend("key");
}

QHash<int, QByteArray> RowsModel::roleNames() const
{
    QHash<int, QByteArray> out;

    for (int i = 0; i < m_roles.size(); ++i)
    {
        out.insert(Qt::UserRole + i, m_roles[i]);
    }

    return out;
}

QVariant RowsModel::data(const QModelIndex& index, int role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid) || role < Qt::UserRole ||
        role >= Qt::UserRole + m_roles.size())
    {
        return {};
    }

    return m_rows[index.row()].value(QString::fromLatin1(m_roles[role - Qt::UserRole]));
}

int RowsModel::find(const QString& key, int from) const
{
    for (int i = from; i < m_rows.size(); ++i)
    {
        if (m_rows[i].value(QStringLiteral("key")).toString() == key)
        {
            return i;
        }
    }

    return -1;
}

int RowsModel::rowOf(const QString& key) const
{
    return find(key, 0);
}

void RowsModel::drop(const QList<QVariantMap>& rows)
{
    QSet<QString> stay;

    for (const QVariantMap& r : rows)
    {
        stay.insert(r.value(QStringLiteral("key")).toString());
    }

    for (int i = count() - 1; i >= 0; --i)
    {
        if (stay.contains(m_rows[i].value(QStringLiteral("key")).toString()))
        {
            continue;
        }

        beginRemoveRows({}, i, i);
        m_rows.removeAt(i);
        endRemoveRows();
    }
}

void RowsModel::put(const QList<QVariantMap>& rows)
{
    const int before = count();

    drop(rows);

    for (int i = 0; i < rows.size(); ++i)
    {
        const int at = find(rows[i].value(QStringLiteral("key")).toString(), i);

        if (at < 0)
        {
            beginInsertRows({}, i, i);
            m_rows.insert(i, rows[i]);
            endInsertRows();
            continue;
        }

        if (at != i)
        {
            beginMoveRows({}, at, at, {}, i);
            m_rows.move(at, i);
            endMoveRows();
        }

        if (m_rows[i] == rows[i])
        {
            continue;
        }

        m_rows[i] = rows[i];
        emit dataChanged(index(i), index(i));
    }

    if (count() > rows.size())
    {
        // the same key twice
        beginRemoveRows({}, int(rows.size()), count() - 1);
        m_rows.resize(rows.size());
        endRemoveRows();
    }

    if (before != count())
    {
        emit countChanged();
    }
}

} // namespace updraft::quick_style
