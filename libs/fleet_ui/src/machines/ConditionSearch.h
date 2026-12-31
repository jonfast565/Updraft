// +--------------------------------------------------------------------------------------------------+
// | File:        ConditionSearch.h                                                                   |
// | Description: Holds the list of machines to a condition in the rule language, to a smart group,   |
// |              or to both.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <QDateTime>
#include <QString>
#include <QStringList>
#include <QTimer>

namespace updraft::fleet_ui
{

class ConsoleCore;
class MachineList;
class MachinesDesk;

// Holds the list of machines to a condition in the rule language, to a smart group, or to both. The server judges it.
class ConditionSearch
{
public:
    ConditionSearch(MachinesDesk& desk, ConsoleCore* core, MachineList* list);

    const QString& typed() const { return m_typed; }

    const QString& smartGroup() const { return m_smart; }

    const QString& found() const { return m_found; }

    bool wrong() const { return m_wrong; }

    bool stale() const { return m_stale; }

    bool searching() const { return m_searching; }

    bool asks() const { return !m_where.isEmpty(); }

    void setSmartGroup(const QString& id);
    void find(const QString& condition, bool now); // now: not after a pause in the typing
    void judge();
    void restore(const QString& condition, const QString& smartGroup);
    void backAgain();      // the server: what failed meanwhile is asked again
    void sortingChanged(); // a smart group has another condition, or is gone

private:
    void putFound(const QString& problem, const QStringList& ids, int undetermined); // the server's answer
    QString asked() const; // the smart group and what was typed, as one condition
    void setFound(const QString& text, bool wrong, bool stale = false);

    MachinesDesk& m_desk;
    ConsoleCore* m_core;
    MachineList* m_list;
    QTimer m_typing;
    QString m_smart;
    QString m_typed;
    QString m_where; // the condition the list is held to
    QString m_found;
    QDateTime m_foundAt; // when the server last answered m_where
    bool m_wrong = false;
    bool m_stale = false;
    bool m_searching = false;
};

} // namespace updraft::fleet_ui
