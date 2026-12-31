// +--------------------------------------------------------------------------------------------------+
// | File:        ResultsBoard.h                                                                      |
// | Description: The combined results of a push, several pushes or a staged rollout for a Qt Quick   |
// |              window: what they came to, the machines in groups, each with its output, and a      |
// |              table when every machine gave one value.                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/Export.h"
#include "updraft/fleet_forms/BackgroundJob.h"
#include "updraft/fleet_forms/ResultsRead.h"
#include "updraft/fleet_forms/ResultsSink.h"
#include "updraft/fleet_forms/RowsModel.h"

#include <QTimer>
#include <QtQml/qqmlregistration.h>
#include "updraft/results/Group.h"
#include "updraft/results/Groups.h"

namespace updraft::fleet_ui
{

// The combined results of a push, several pushes or a staged rollout for a Qt Quick window: what they came to, the
// machines in groups, each with its output, and a table when every machine gave one value.
class UPDRAFT_FLEET_FORMS_EXPORT ResultsBoard : public QObject, public ResultsSink
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by ResultsWindows")
    Q_PROPERTY(int state READ state NOTIFY changed FINAL)
    Q_PROPERTY(QString words READ words NOTIFY changed FINAL) // of the states without rows
    Q_PROPERTY(QString detail READ detail NOTIFY changed FINAL)
    Q_PROPERTY(QString title READ title NOTIFY changed FINAL)
    Q_PROPERTY(QString progress READ progress NOTIFY changed FINAL)
    Q_PROPERTY(int progressTone READ progressTone NOTIFY changed FINAL)
    Q_PROPERTY(QString note READ note NOTIFY changed FINAL) // what is left out, and what went wrong
    Q_PROPERTY(int noteTone READ noteTone NOTIFY changed FINAL)
    Q_PROPERTY(QString sealNote READ sealNote NOTIFY changed
                   FINAL) // about the encryption of the output, "" for nothing to say
    Q_PROPERTY(int sealTone READ sealTone NOTIFY changed FINAL)
    Q_PROPERTY(bool locked READ locked NOTIFY changed FINAL) // some of it opens with no key here

    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY filterChanged FINAL)
    Q_PROPERTY(QStringList outcomes READ outcomes CONSTANT FINAL)
    Q_PROPERTY(int outcome READ outcome WRITE setOutcome NOTIFY filterChanged FINAL)
    Q_PROPERTY(QStringList rings READ rings NOTIFY changed FINAL) // "All rings" and each; empty for no rollout
    Q_PROPERTY(int ring READ ring WRITE setRing NOTIFY filterChanged FINAL)
    Q_PROPERTY(
        bool byOutput READ byOutput NOTIFY changed FINAL) // grouped by what was printed, so something can be ignored
    Q_PROPERTY(bool ignoreBlanks READ ignoreBlanks WRITE setIgnoreBlanks NOTIFY filterChanged FINAL)
    Q_PROPERTY(bool ignoreNames READ ignoreNames WRITE setIgnoreNames NOTIFY filterChanged FINAL)
    Q_PROPERTY(QString ignoreValues READ ignoreValues WRITE setIgnoreValues NOTIFY filterChanged FINAL)

    Q_PROPERTY(QStringList tabs READ tabs NOTIFY changed FINAL) // Values only when there is one per machine
    Q_PROPERTY(int tab READ tab WRITE setTab NOTIFY changed FINAL)
    Q_PROPERTY(QString summary READ summary NOTIFY changed FINAL)

    Q_PROPERTY(updraft::quick_style::RowsModel* groups READ groups CONSTANT FINAL) // text, line, tone
    Q_PROPERTY(QString group READ group WRITE setGroup NOTIFY changed FINAL)
    Q_PROPERTY(QString groupNames READ groupNames NOTIFY changed FINAL)
    Q_PROPERTY(QStringList groupMachines READ groupMachines NOTIFY changed FINAL)
    Q_PROPERTY(int groupMachine READ groupMachine WRITE setGroupMachine NOTIFY changed FINAL)
    Q_PROPERTY(bool canCompare READ canCompare NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNotCompare READ whyNotCompare NOTIFY changed FINAL)
    Q_PROPERTY(bool compare READ compare WRITE setCompare NOTIFY changed FINAL)
    Q_PROPERTY(QString groupText READ groupText NOTIFY changed FINAL)

    Q_PROPERTY(updraft::quick_style::RowsModel* machines READ machines CONSTANT FINAL) // cells, tone
    Q_PROPERTY(QVariantList machineColumns READ machineColumns NOTIFY changed FINAL)   // text, chars (how wide)
    Q_PROPERTY(int machineSort READ machineSort NOTIFY changed FINAL) // the column, -1 for as they came
    Q_PROPERTY(bool machineDown READ machineDown NOTIFY changed FINAL)
    Q_PROPERTY(QString machine READ machine WRITE setMachine NOTIFY changed FINAL)
    Q_PROPERTY(QString machineText READ machineText NOTIFY changed FINAL)
    Q_PROPERTY(updraft::quick_style::RowsModel* values READ values CONSTANT FINAL)
    Q_PROPERTY(QVariantList valueColumns READ valueColumns NOTIFY changed FINAL)
    Q_PROPERTY(int valueSort READ valueSort NOTIFY changed FINAL)
    Q_PROPERTY(bool valueDown READ valueDown NOTIFY changed FINAL)

    Q_PROPERTY(bool canSave READ canSave NOTIFY changed FINAL)
    Q_PROPERTY(QString said READ said NOTIFY saidChanged FINAL) // how copying or saving went
    Q_PROPERTY(int saidTone READ saidTone NOTIFY saidChanged FINAL)
public:
    enum State
    {
        Shown,
        Loading,
        Empty,
        NoMatch,
        Failed
    };
    Q_ENUM(State)

    enum Tab
    {
        Summary,
        Groups,
        Machines,
        Values
    };
    Q_ENUM(Tab)
    using AskPath = std::function<QString(QString* filter)>;

    explicit ResultsBoard(QObject* parent = nullptr);
    void clear(const QString& why, Blank blank) override;
    void setReport(const results::Report& report, ResultsRead::Texts texts, const QString& problem) override;
    void onlyMachines(const QStringList& ids); // empty = every machine of the push

    void setAskPath(AskPath ask) { m_askPath = std::move(ask); }

    void saveTo(const QString& path, results::ResultFile::Format format);

    const results::Report& report() const { return m_report; }

    const std::vector<std::size_t>& visibleRows() const { return m_answer.which; }

    bool working() const { return m_working; }

    int state() const;
    QString words() const;
    QString detail() const;

    QString title() const { return m_title; }

    void setCalled(const QString& name) { m_called = name; } // before it is shown: a script by its name

    QString progress() const { return m_progress; }

    int progressTone() const { return int(m_progressTone); }

    QString note() const;

    int noteTone() const { return int(m_problem.isEmpty() ? ui_style::Tone::Neutral : ui_style::Tone::Danger); }

    QString sealNote() const;

    void keysCame() { m_keysCame = true; } // the next report was read with them

    int sealTone() const;

    bool locked() const { return has(results::Row::Text::Sealed); }

    QString search() const { return m_filter.find; }

    void setSearch(const QString& s)
    {
        if (s != m_filter.find)
        {
            m_filter.find = s;
            again();
        }
    }

    static QStringList outcomes();
    int outcome() const;
    void setOutcome(int i);

    QStringList rings() const { return m_rings; }

    int ring() const { return m_filter.ring + 1; }

    void setRing(int i)
    {
        m_filter.ring = i - 1;
        again();
    }

    bool byOutput() const { return results::Groups::outputFirst(m_report); }

    bool ignoreBlanks() const { return m_filter.ignore.blanks; }

    void setIgnoreBlanks(bool on)
    {
        m_filter.ignore.blanks = on;
        again();
    }

    bool ignoreNames() const { return m_filter.ignore.names; }

    void setIgnoreNames(bool on)
    {
        m_filter.ignore.names = on;
        again();
    }

    QString ignoreValues() const { return m_ignoreValues; }

    void setIgnoreValues(const QString& list);

    QStringList tabs() const;

    int tab() const { return m_tab; }

    void setTab(int t);

    QString summary() const { return m_summary; }

    RowsModel* groups() { return &m_groups; }

    QString group() const { return m_group; }

    void setGroup(const QString& key);

    QString groupNames() const { return ResultsRead::named(m_groupMachines); }

    QStringList groupMachines() const { return m_groupMachines; }

    int groupMachine() const { return m_groupMachine; }

    void setGroupMachine(int i);

    bool canCompare() const { return whyNotCompare().isEmpty(); }

    QString whyNotCompare() const;

    bool compare() const { return m_compare; }

    void setCompare(bool on);

    QString groupText() const { return m_groupText; }

    RowsModel* machines() { return &m_machines; }

    QVariantList machineColumns() const { return m_machineTable.columns; }

    int machineSort() const { return m_machineTable.sort; }

    bool machineDown() const { return m_machineTable.down; }

    QString machine() const { return m_machine; }

    void setMachine(const QString& key);

    QString machineText() const { return m_machineText; }

    RowsModel* values() { return &m_values; }

    QVariantList valueColumns() const { return m_valueTable.columns; }

    int valueSort() const { return m_valueTable.sort; }

    bool valueDown() const { return m_valueTable.down; }

    bool canSave() const { return m_texts && !m_answer.which.empty(); }

    QString said() const { return m_said; }

    int saidTone() const { return int(m_saidTone); }

    Q_INVOKABLE void sortMachines(int column); // the same column again turns it round
    Q_INVOKABLE void sortValues(int column);
    Q_INVOKABLE void clearFilters();
    Q_INVOKABLE QString text() const; // what Copy puts on the clipboard
    Q_INVOKABLE void copy();
    Q_INVOKABLE void save();

    Q_INVOKABLE void openKey() { emit keyWanted(); }

    Q_INVOKABLE void forgetSaid() { say({}, ui_style::Tone::None); }

signals:
    void changed();
    void filterChanged();
    void saidChanged();
    void keyWanted();
    void saved(bool ok, const QString& message);

private:
    struct UPDRAFT_FLEET_FORMS_EXPORT Table
    {
        QVariantList columns;
        QList<QVariantMap> rows;
        int sort = -1;
        bool down = false;
        void turn(int column);
        QList<QVariantMap> sorted() const;
        void measure(const QStringList& header);
    };

    static QString q(const std::string& s);

    void again(); // filters and groups, off the GUI thread
    void work();
    void render();
    void renderGroups();
    void renderMachines();
    void renderValues();
    void readGroup();
    const results::Group* chosenGroup() const;
    bool has(results::Row::Text t) const;

    bool byServer() const { return has(results::Row::Text::ServerOpened) || has(results::Row::Text::ServerPart); }

    bool filtered() const;
    void say(const QString& text, ui_style::Tone tone);
    results::ResultFile::Options options() const;
    static bool before(const QString& a, const QString& b);
    static QString keyOf(const results::Row& r);

    // what is shown, and what replaces it once it is grouped
    results::Report m_report;
    results::Report m_incoming;
    ResultsRead::Texts m_texts;
    ResultsRead::Filter m_filter;
    ResultsRead::Answer m_answer;
    Blank m_blank = Blank::Nothing;
    QString m_called;
    QString m_why;
    QString m_title;
    QString m_progress;
    QString m_problem;
    QString m_ignoreValues;
    QString m_summary;
    QString m_said;
    ui_style::Tone m_progressTone = ui_style::Tone::Neutral;
    ui_style::Tone m_saidTone = ui_style::Tone::None;
    QStringList m_rings;
    int m_tab = Summary;
    bool m_working = false;
    bool m_ready = false;
    bool m_compare = false;
    bool m_keysCame = false;
    bool m_tried = false;
    RowsModel m_groups;
    RowsModel m_machines;
    RowsModel m_values;
    QString m_group;
    QString m_groupText;
    QString m_machine;
    QString m_machineText;
    QStringList m_groupMachines;
    int m_groupMachine = 0;
    Table m_machineTable;
    Table m_valueTable;
    BackgroundJob m_job{ this };
    BackgroundJob m_saving{ this };
    QTimer m_soon; // a report changes with every machine's output: once is enough
    AskPath m_askPath;
};

} // namespace updraft::fleet_ui
