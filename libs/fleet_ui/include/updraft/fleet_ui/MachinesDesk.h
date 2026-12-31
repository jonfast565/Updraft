// +--------------------------------------------------------------------------------------------------+
// | File:        MachinesDesk.h                                                                      |
// | Description: The Machines page without its window: the list with its filters, the machine or     |
// |              machines chosen, and what can be done with them.                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/CommandAction.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_ui/MachineAbout.h"
#include "updraft/fleet_ui/MachineDetail.h"
#include "updraft/fleet_ui/MachineList.h"

#include <QSettings>
#include <QTimer>

namespace updraft::fleet_ui
{

// The Machines page without its window: the list with its filters, the machine or machines chosen, and what can be done
// with them. Every action is about the machines chosen now, and says how many those are.
class UPDRAFT_FLEET_UI_EXPORT MachinesDesk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by ConsoleDesk")
    Q_PROPERTY(updraft::fleet_ui::MachineList* list READ list CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::MachineDetail* detail READ detail CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::MachineAbout* about READ about CONSTANT FINAL)
    Q_PROPERTY(int state READ state NOTIFY changed FINAL)
    Q_PROPERTY(QString problem READ problem NOTIFY changed FINAL)
    Q_PROPERTY(int total READ total NOTIFY changed FINAL)
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY filtered FINAL)
    Q_PROPERTY(QString status READ status WRITE setStatus NOTIFY filtered FINAL) // "", a presence, or Attention
    Q_PROPERTY(QString group READ group WRITE setGroup NOTIFY filtered FINAL)
    Q_PROPERTY(QString tag READ tag WRITE setTag NOTIFY filtered FINAL)
    Q_PROPERTY(QStringList groups READ groups NOTIFY changed FINAL)
    Q_PROPERTY(QStringList tags READ tags NOTIFY changed FINAL)
    Q_PROPERTY(QVariantList categories READ categories NOTIFY changed FINAL)
    Q_PROPERTY(QVariantMap values READ values NOTIFY filtered FINAL)
    Q_PROPERTY(QVariantList smartGroups READ smartGroups NOTIFY changed FINAL)
    Q_PROPERTY(QString smartGroup READ smartGroup WRITE setSmartGroup NOTIFY filtered FINAL)
    Q_PROPERTY(QString condition READ condition NOTIFY filtered FINAL)
    Q_PROPERTY(QString found READ found NOTIFY filtered FINAL) // what the condition found, or is wrong with it
    Q_PROPERTY(bool wrong READ wrong NOTIFY filtered FINAL)
    Q_PROPERTY(bool stale READ stale NOTIFY filtered
                   FINAL) // the condition could not be asked for again: the answer before stands
    Q_PROPERTY(QVariantList filters READ filters NOTIFY filtered FINAL) // [{key, text}] that are on, but the search
    Q_PROPERTY(int sortColumn READ sortColumn NOTIFY sorted FINAL)
    Q_PROPERTY(bool descending READ descending NOTIFY sorted FINAL)
    Q_PROPERTY(int chosen READ chosen NOTIFY chosenChanged FINAL)
    Q_PROPERTY(QString chosenText READ chosenText NOTIFY chosenChanged FINAL)  // "3 machines", or the one's name
    Q_PROPERTY(QVariantList chosenBy READ chosenBy NOTIFY chosenChanged FINAL) // [{status, tone, machines}]
    Q_PROPERTY(int asleep READ asleep NOTIFY chosenChanged FINAL)              // of the chosen, those not online
    Q_PROPERTY(QString wakeText READ wakeText NOTIFY chosenChanged FINAL)
    Q_PROPERTY(QString whyNotForget READ whyNotForget NOTIFY chosenChanged FINAL)
    Q_PROPERTY(QString whyNotTerminal READ whyNotTerminal NOTIFY chosenChanged FINAL)
    Q_PROPERTY(QString whyNotManage READ whyNotManage NOTIFY chosenChanged FINAL)
    Q_PROPERTY(QString whyNotDesktop READ whyNotDesktop NOTIFY chosenChanged FINAL)
    Q_PROPERTY(QString whyNotAccounts READ whyNotAccounts NOTIFY chosenChanged FINAL)
    Q_PROPERTY(QString whyNotVms READ whyNotVms NOTIFY chosenChanged FINAL)
    Q_PROPERTY(QString whyNot READ whyNot NOTIFY chosenChanged FINAL) // the role doesn't allow changes; "" when it does
public:
    enum State
    {
        Shown,
        SignedOut,
        Loading,
        Failed,
        Empty,
        NoMatch,
        Searching
    };
    Q_ENUM(State)

    enum Column
    {
        Name = MachinesModel::Name,
        Status = MachinesModel::Status,
        Groups = MachinesModel::Groups,
        Tags = MachinesModel::Tags,
        Software = MachinesModel::Software,
        LastSeen = MachinesModel::LastSeen,
        Compliance = MachinesModel::Compliance
    };
    Q_ENUM(Column)
    static constexpr const char* kAttention = "Attention";
    explicit MachinesDesk(ConsoleCore* core, QObject* parent = nullptr);

    MachineList* list() { return &m_list; }

    MachineDetail* detail() { return &m_detail; }

    MachineAbout* about() { return &m_about; }

    int state() const;

    QString problem() const;

    int total() const { return m_machines.rowCount(); }

    QString search() const { return m_search; }

    void setSearch(const QString& s);

    QString status() const { return m_status; }

    void setStatus(const QString& s);

    QString group() const { return m_group; }

    void setGroup(const QString& g);

    QString tag() const { return m_tag; }

    void setTag(const QString& t);

    const QStringList& groups() const { return m_groups; }

    // The categories somebody gave values: [{id, name, values: [{tag, text}]}], where the tag is "" for any and "-" for
    // not set.
    QVariantList categories() const;

    QVariantMap values() const { return m_values; } // which value of each is looked for

    QVariantList smartGroups() const; // [{id, name}]

    QString smartGroup() const { return m_smart; }

    void setSmartGroup(const QString& id);

    const QStringList& tags() const { return m_tags; }

    QString condition() const { return m_typed; }

    QString found() const { return m_found; }

    bool wrong() const { return m_wrong; }

    bool stale() const { return m_stale; }

    QVariantList filters() const;

    int sortColumn() const { return m_list.sortColumn(); }

    bool descending() const { return m_list.sortOrder() == Qt::DescendingOrder; }

    int chosen() const { return int(m_list.chosen().size()); }

    QString chosenText() const;
    QVariantList chosenBy() const;

    int asleep() const { return int(sleepers().size()); }

    QString wakeText() const; // one machine is woken at once, several are asked about
    QString whyNotForget() const;
    QString whyNot() const;

    // The same for one machine, and what its system can't do.
    QString whyNotTerminal() const { return whyNotOne(fleet::CommandAction::Terminal); }

    QString whyNotManage() const { return whyNotOne(fleet::CommandAction::Manage); }

    QString whyNotDesktop() const { return whyNotOne(fleet::CommandAction::Desktop); }

    QString whyNotAccounts() const { return whyNotOne(fleet::CommandAction::LocalAccount); }

    QString whyNotVms() const { return whyNotOne(fleet::CommandAction::Vm); }

    Q_INVOKABLE void sortBy(int column);
    Q_INVOKABLE void setValue(const QString& category, const QString& tag);
    Q_INVOKABLE void find(const QString& condition, bool now);        // now: not after a pause in the typing
    Q_INVOKABLE QVariantMap completions(const QString& before) const; // {items, prefix}: what may come next

    Q_INVOKABLE void again() { judge(); }

    Q_INVOKABLE void clearFilter(const QString& key);
    Q_INVOKABLE void clearFilters();
    Q_INVOKABLE void open(const QString& id);         // this machine, whatever hides it now
    Q_INVOKABLE void showOnly(const QString& status); // from a figure on the overview

    Q_INVOKABLE void send();
    Q_INVOKABLE void runScript();
    Q_INVOKABLE void wake();
    Q_INVOKABLE void editAbout();
    Q_INVOKABLE void terminal();
    Q_INVOKABLE void manage(); // its services, processes and log
    Q_INVOKABLE void desktop();
    Q_INVOKABLE QVariantList results() const; // [{command, text}] all of them had
    Q_INVOKABLE void showResults(const QString& command);
    Q_INVOKABLE void askToForget();
    Q_INVOKABLE void forget(); // those it was asked about
    Q_INVOKABLE void exportCsv();

    void setAskPath(std::function<QString()> ask) { m_askPath = std::move(ask); }

    void saveView(QSettings& to) const;
    void restoreView(const QSettings& from);
    void empty(); // signed out: nothing of it stays

signals:
    void changed();
    void filtered();
    void sorted();
    void chosenChanged();
    void forgetAsked(const QString& title, const QString& words);

private:
    void refresh();
    void backAgain();
    void gather();
    void judge();
    void putFound(const QString& problem, const QStringList& ids, int undetermined); // the server's answer
    QString asked() const; // the smart group and what was typed, as one condition
    void sortingChanged();
    void applyValues();
    void dropGoneValues();                       // of categories that are gone
    QStringList tagsOf(const QString& id) const; // of a category
    void setFound(const QString& text, bool wrong, bool stale = false);
    void follow();
    QStringList sleepers() const;

    QString whyNotOne(fleet::CommandAction a) const;

    QJsonObject machine(const QString& id) const { return m_machines.machineAt(m_machines.rowOfId(id)); }

    QStringList names(const QStringList& ids) const;

    ConsoleCore* m_core;
    MachinesModel m_machines;
    MachineList m_list;
    MachineDetail m_detail;
    MachineAbout m_about;
    QTimer m_typing;
    QString m_search;
    QString m_status;
    QString m_group;
    QString m_tag;
    QString m_smart;
    QVariantMap m_values; // category: tag, or "-"
    // m_where: the condition the list is held to
    QString m_typed;
    QString m_where;
    QString m_found;
    QDateTime m_foundAt; // when the server last answered m_where
    bool m_wrong = false;
    bool m_stale = false;
    bool m_searching = false;
    bool m_got = false;
    // in use, for the filters
    QStringList m_groups;
    QStringList m_tags;
    QStringList m_forgetting;
    std::function<QString()> m_askPath;
};

} // namespace updraft::fleet_ui
