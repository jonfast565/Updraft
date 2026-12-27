// +--------------------------------------------------------------------------------------------------+
// | File:        SettingsDesk.h                                                                      |
// | Description: The settings of the agents on this computer: what is in force and who decided it.   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/client/SettingsClient.h"
#include "updraft/io/QtReactor.h"
#include "updraft/quick_style/RowsModel.h"
#include "updraft/settings/SettingDrafts.h"
#include "updraft/settings_ui/SettingForm.h"
#include "updraft/ui/AgentHelper.h"
#include "updraft/ui/Export.h"
#include "updraft/ui/JoinForm.h"

#include <QObject>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

#include <map>
#include <memory>
#include <optional>
#include <vector>

namespace updraft::ui
{

// The settings of the agents on this computer: what is in force and who decided it. What a person changes is collected
// and saved at once, by updraftd with an administrator's rights; the window itself never writes the file.
class UPDRAFT_UI_EXPORT SettingsDesk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by AgentDesk")
    Q_PROPERTY(State state READ state NOTIFY changed FINAL)
    Q_PROPERTY(QString problem READ problem NOTIFY changed FINAL)   // Failed: why
    Q_PROPERTY(QStringList agents READ agents NOTIFY changed FINAL) // whose settings can be seen
    Q_PROPERTY(int agent READ agent WRITE setAgent NOTIFY changed FINAL)
    Q_PROPERTY(int filter READ filter WRITE setFilter NOTIFY changed FINAL)
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY changed FINAL)
    // group, text, value, from, control, on, options, option, able, changed
    Q_PROPERTY(updraft::quick_style::RowsModel* rows READ rows CONSTANT FINAL)
    Q_PROPERTY(QString chosen READ chosen WRITE choose NOTIFY changed FINAL)
    Q_PROPERTY(QString title READ title NOTIFY changed FINAL) // of the chosen one
    Q_PROPERTY(
        QStringList about READ about NOTIFY changed FINAL) // what the fleet has, what this computer has, what keeps it
    Q_PROPERTY(QString whyNotChange READ whyNotChange NOTIFY changed FINAL)
    Q_PROPERTY(bool opens READ opens NOTIFY changed FINAL) // changing the chosen one opens its sheet
    Q_PROPERTY(QString whyNotClear READ whyNotClear NOTIFY changed FINAL)
    Q_PROPERTY(bool keeps READ keeps NOTIFY changed FINAL)     // the chosen one is kept from the fleet
    Q_PROPERTY(bool canKeep READ canKeep NOTIFY changed FINAL) // it is one the fleet could set
    Q_PROPERTY(int waiting READ waiting NOTIFY changed FINAL)  // changes not saved yet
    Q_PROPERTY(bool busy READ busy NOTIFY changed FINAL)
    Q_PROPERTY(bool asksFirst READ asksFirst NOTIFY changed FINAL) // an administrator is asked for
    Q_PROPERTY(QString whyNotSave READ whyNotSave NOTIFY changed FINAL)
    Q_PROPERTY(QString said READ said NOTIFY changed FINAL)
    Q_PROPERTY(int saidTone READ saidTone NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNotJoin READ whyNotJoin NOTIFY changed FINAL)
    Q_PROPERTY(updraft::settings_ui::SettingForm* form READ form CONSTANT FINAL)
    Q_PROPERTY(updraft::ui::JoinForm* join READ join CONSTANT FINAL)
public:
    enum State
    {
        Off,
        Loading,
        Failed,
        Filled,
        Empty,
        NoMatch
    }; // Off: no agent answers
    Q_ENUM(State)

    enum Filter
    {
        All,
        Here,
        FromFleet,
        Kept
    };
    Q_ENUM(Filter)

    enum Control
    {
        Flag,
        Choice,
        Other
    }; // Other: changed on a sheet
    Q_ENUM(Control)
    using Look = std::function<base::Json(const std::string& program)>; // `updraftd setting-choices`; may take a while
    explicit SettingsDesk(const QStringList& agents, QObject* parent = nullptr);

    void setRun(AgentHelper::Run run) { m_run = std::move(run); } // tests

    void setLook(Look look) { m_look = std::move(look); } // tests

    void start();

    State state() const;
    QString problem() const;
    QStringList agents() const;
    int agent() const;
    void setAgent(int index);

    int filter() const { return m_filter; }

    void setFilter(int filter);

    QString search() const { return m_search; }

    void setSearch(const QString& text);

    quick_style::RowsModel* rows() { return &m_rows; }

    QString chosen() const { return m_chosen; }

    void choose(const QString& path);
    QString title() const;
    QStringList about() const;

    QString whyNotChange() const { return whyNotChange(row()); }

    bool opens() const;
    QString whyNotClear() const;
    bool keeps() const;
    bool canKeep() const;
    int waiting() const;

    bool busy() const { return m_busy; }

    bool asksFirst() const;
    QString whyNotSave() const;
    QString said() const;
    int saidTone() const;
    QString whyNotJoin() const;

    settings_ui::SettingForm* form() { return &m_form; }

    JoinForm* join() { return &m_join; }

    Q_INVOKABLE void set(const QString& path, bool on);     // a flag
    Q_INVOKABLE void pick(const QString& path, int option); // a choice
    Q_INVOKABLE void change();                              // the chosen one: turned over, or its sheet opens
    Q_INVOKABLE void clear();                               // nothing of its own any more
    Q_INVOKABLE void keep();
    Q_INVOKABLE void giveBack();
    Q_INVOKABLE void save();
    Q_INVOKABLE void discard();
    Q_INVOKABLE void dismiss();
    Q_INVOKABLE void again();
    Q_INVOKABLE void beginJoin();

signals:
    void changed();

private:
    using Row = settings::SettingRow;
    using Source = Row::Source;
    using Now = settings::SettingDrafts::Now;

    struct Agent
    {
        std::string name;
        std::unique_ptr<client::SettingsClient> client;
        settings::SettingDrafts drafts;
        base::Json known; // SettingChoices
        bool looked = false;
        QString undone; // told, and put away

        const base::Json& view() const { return client->view(); }

        bool everybody() const { return view()["scope"].asString() != "user"; }
    };

    static QString q(const std::string& s);
    static base::Json ask(const std::string& program);

    void heard(Agent* a);
    Agent* current() const;
    std::vector<Agent*> seen() const;

    const Row* row() const { return rowOf(m_chosen.toStdString()); }

    const Row* rowOf(const std::string& path) const;

    Now now(const Row& r) const { return current()->drafts.now(r); }

    bool fits(const Row& r, const Now& n) const;
    QVariantMap shown(const Row& setting) const;
    static QStringList choiceWords(const std::string& path, const std::vector<std::string>& choices);
    QList<QVariantMap> fitting() const; // those the filter and the search let through, by section
    QString whyNotChange(const Row* r) const;
    static QString words(const std::string& path, const base::Json& value);
    static QString fromText(Source s);
    static QString stands(const Row& r);
    void put(const std::string& path, const base::Json& value);
    void lookAround(Agent* a);
    void offer();
    void refill();
    void say(const QString& text, int tone);
    void apply(const std::string& name, const std::string& text);
    void applied(const std::string& name, const AgentHelper::Result& r);
    io::QtReactor m_reactor; // before the clients, which run on it
    std::vector<std::unique_ptr<Agent>> m_agents;
    std::string m_agent; // by name: one may come later
    quick_style::RowsModel m_rows;
    settings_ui::SettingForm m_form;
    JoinForm m_join;
    AgentHelper::Run m_run = &AgentHelper::run;
    Look m_look;
    QString m_chosen;
    QString m_search;
    QString m_said;
    int m_filter = All;
    int m_saidTone = 1;
    bool m_busy = false;
};

} // namespace updraft::ui
