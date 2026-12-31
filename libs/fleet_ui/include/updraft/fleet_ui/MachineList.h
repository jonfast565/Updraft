// +--------------------------------------------------------------------------------------------------+
// | File:        MachineList.h                                                                       |
// | Description: The machines a Qt Quick list shows, and which of them are chosen.                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_ui/MachineFilterModel.h"
#include "updraft/fleet_forms/MachinesModel.h"

#include <QSet>
#include <QtQml/qqmlregistration.h>

namespace updraft::fleet_ui
{

// The machines a Qt Quick list shows, and which of them are chosen. Only what is shown can be chosen: a machine that a
// filter hides leaves the choice, so what an action says it reaches is what it reaches.
class UPDRAFT_FLEET_UI_EXPORT MachineList : public MachineFilterModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by MachinesDesk")
    Q_PROPERTY(int count READ count NOTIFY countChanged FINAL)
    Q_PROPERTY(QStringList chosen READ chosen NOTIFY chosenChanged FINAL)
    Q_PROPERTY(QString cursor READ cursor NOTIFY chosenChanged FINAL) // where the keyboard is
public:
    enum
    {
        ChosenRole = MachinesModel::LastRole
    };

    explicit MachineList(MachinesModel* machines, QObject* parent = nullptr);

    int count() const { return rowCount(); }

    QStringList chosen() const; // in the order shown

    QString cursor() const { return m_cursor; }

    void setAttention(bool only); // those that need a person
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    Q_INVOKABLE int rowOf(const QString& id) const;
    Q_INVOKABLE void choose(const QString& id); // this one and no other
    Q_INVOKABLE void toggle(const QString& id);
    Q_INVOKABLE void extendTo(const QString& id); // from the one chosen last
    Q_INVOKABLE void chooseAll();
    Q_INVOKABLE void clear();
    Q_INVOKABLE void step(int by, bool extend);

signals:
    void countChanged();
    void chosenChanged();

protected:
    bool filterAcceptsRow(int row, const QModelIndex& parent) const override;

private:
    QString idAt(int row) const { return index(row, 0).data(MachinesModel::IdRole).toString(); }

    void put(QSet<QString> ids, const QString& cursor);
    void prune();
    QSet<QString> m_chosen;
    QString m_anchor;
    QString m_cursor;
    bool m_attention = false;
};

} // namespace updraft::fleet_ui
