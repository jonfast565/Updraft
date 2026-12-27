// +--------------------------------------------------------------------------------------------------+
// | File:        RowsModel.h                                                                         |
// | Description: Rows for a Qt Quick list, each with a "key".                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/quick_style/Export.h"

#include <QAbstractListModel>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

namespace updraft::quick_style
{

// Rows for a Qt Quick list, each with a "key". A new set of rows is compared with the old one, so what stays keeps its
// place, its focus and its scroll position.
class UPDRAFT_QUICK_STYLE_EXPORT RowsModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(int count READ count NOTIFY countChanged FINAL)
public:
    explicit RowsModel(QList<QByteArray> roles, QObject* parent = nullptr); // besides "key"
    void put(const QList<QVariantMap>& rows);

    const QList<QVariantMap>& rows() const { return m_rows; }

    int count() const { return int(m_rows.size()); }

    Q_INVOKABLE int rowOf(const QString& key) const;

    int rowCount(const QModelIndex& parent = {}) const override { return parent.isValid() ? 0 : count(); }

    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

signals:
    void countChanged();

private:
    void drop(const QList<QVariantMap>& rows);
    int find(const QString& key, int from) const;
    QList<QByteArray> m_roles;
    QList<QVariantMap> m_rows;
};

} // namespace updraft::quick_style
