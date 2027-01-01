// +--------------------------------------------------------------------------------------------------+
// | File:        MachineDetails.h                                                                    |
// | Description: What the console says about the machines that are chosen, one or many: a row for    |
// |              each, with its details below it while it is open.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_ui/MachineDetail.h"

#include <QStringList>

#include <map>
#include <memory>

namespace updraft::fleet_ui
{

// What the console says about the machines that are chosen, one or many: a row for each, with its details below it
// while it is open. Only those on screen are asked for, and what has gone from it is forgotten.
class UPDRAFT_FLEET_UI_EXPORT MachineDetails : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by MachinesDesk")
    Q_PROPERTY(updraft::quick_style::RowsModel* rows READ rows CONSTANT FINAL) // text, line, tone, open
    Q_PROPERTY(bool several READ several NOTIFY changed FINAL)
    Q_PROPERTY(int tab READ tab WRITE setTab NOTIFY changed FINAL) // a MachineDetail::Tab, for all of them
    Q_PROPERTY(QVariantList tabs READ tabs NOTIFY changed FINAL)   // {tab, text}: those that say something
    Q_PROPERTY(bool allClosed READ allClosed NOTIFY changed FINAL)
    Q_PROPERTY(updraft::fleet_ui::TransfersDesk* transfers READ transfers CONSTANT FINAL)
public:
    explicit MachineDetails(ConsoleCore* core, QObject* parent = nullptr);
    ~MachineDetails() override;

    void show(const QList<QJsonObject>& listed); // as the list has them
    void again();                                // asks for what is on screen
    void backAgain();                            // the server answers again: what failed meanwhile
    void said();                                 // how long ago things were, once a minute

    MachineDetail* one() { return &m_one; } // while only one is chosen

    RowsModel* rows() { return &m_rows; }

    bool several() const { return m_listed.size() > 1; }

    int tab() const { return several() ? m_tab : m_one.tab(); }

    void setTab(int tab);
    QVariantList tabs() const;
    bool allClosed() const;

    TransfersDesk* transfers() { return &m_transfers; }

    Q_INVOKABLE updraft::fleet_ui::MachineDetail* take(const QString& machine); // for a row that is on screen
    Q_INVOKABLE void release(const QString& machine);                           // once for each take
    Q_INVOKABLE void toggle(const QString& machine);
    Q_INVOKABLE void toggleAll(); // closes all, or opens them when all are closed

signals:
    void changed();
    void ruleWanted(const QString& rule);

private:
    struct Shown
    {
        std::unique_ptr<MachineDetail> detail;
        int uses = 0;
    };

    void put();
    void follow(MachineDetail* detail);
    bool any(bool (MachineDetail::*has)() const) const; // of those on screen
    QJsonObject listed(const QString& machine) const;

    ConsoleCore* m_core;
    MachineDetail m_one;
    TransfersDesk m_transfers;
    RowsModel m_rows;
    QList<QJsonObject> m_listed;
    QStringList m_closed;
    std::map<QString, Shown> m_shown;
    int m_tab = MachineDetail::Summary;
};

} // namespace updraft::fleet_ui
