// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptsDesk.h                                                                       |
// | Description: The Scripts page: what ran on which machine, newest first, with the chosen one's    |
// |              text, output and checks.                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/console_core/ApprovedScripts.h"
#include "updraft/console_core/ScriptOrigin.h"
#include "updraft/fleet_ui/CommandOutput.h"
#include "updraft/fleet_ui/Export.h"
#include "updraft/keys/State.h"

#include <QObject>

namespace updraft::fleet_ui
{

class ConsoleCore;

// The Scripts page: what ran on which machine, newest first, with the chosen one's text, output and checks. Several can
// be chosen to stop or pause them together. Looking is for every role; controlling and running again are not.
class UPDRAFT_FLEET_UI_EXPORT ScriptsDesk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by ConsoleDesk")
    Q_PROPERTY(updraft::quick_style::RowsModel* list READ list CONSTANT FINAL) // text, line, tone, when, chosen
    Q_PROPERTY(QString cursor READ cursor NOTIFY changed FINAL)                // the one chosen last
    Q_PROPERTY(int chosen READ chosen NOTIFY changed FINAL)                    // how many
    Q_PROPERTY(int kind READ kind WRITE setKind NOTIFY changed FINAL)
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY changed FINAL)
    Q_PROPERTY(QStringList machines READ machines NOTIFY changed
                   FINAL) // "All machines", "3 machines" if several are wanted, then each
    Q_PROPERTY(int machine READ machine WRITE setMachine NOTIFY changed FINAL) // into machines
    Q_PROPERTY(int state READ state NOTIFY changed FINAL)
    Q_PROPERTY(QString title READ title NOTIFY changed FINAL) // in place of the rows
    Q_PROPERTY(QString words READ words NOTIFY changed FINAL)
    Q_PROPERTY(QString stale READ stale NOTIFY changed FINAL) // the rows are from before, and from when
    Q_PROPERTY(QString kept READ kept NOTIFY changed FINAL)
    Q_PROPERTY(QString name READ name NOTIFY changed FINAL)
    Q_PROPERTY(QString status READ status NOTIFY changed FINAL)
    Q_PROPERTY(int tone READ tone NOTIFY changed FINAL)
    Q_PROPERTY(QString about READ about NOTIFY changed FINAL)    // exit code, checks, who approved it
    Q_PROPERTY(QVariantList acts READ acts NOTIFY changed FINAL) // [{op, text, on, why}]: stop, pause, resume
    Q_PROPERTY(QString actsNote READ actsNote NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNot READ whyNot NOTIFY changed FINAL) // the role doesn't allow it
    Q_PROPERTY(int tab READ tab WRITE setTab NOTIFY changed FINAL)
    Q_PROPERTY(QString script READ script NOTIFY scriptChanged FINAL)
    Q_PROPERTY(QString language READ language NOTIFY scriptChanged FINAL) // the interpreter's id
    Q_PROPERTY(QString noScript READ noScript NOTIFY scriptChanged FINAL) // in place of the text
    Q_PROPERTY(QString source READ source NOTIFY scriptChanged FINAL)     // whose text it is
    Q_PROPERTY(int sourceTone READ sourceTone NOTIFY scriptChanged FINAL)
    Q_PROPERTY(QString sealNote READ sealNote NOTIFY scriptChanged FINAL) // about its encryption, "" for nothing to say
    Q_PROPERTY(int sealTone READ sealTone NOTIFY scriptChanged FINAL)
    Q_PROPERTY(bool locked READ locked NOTIFY scriptChanged FINAL) // encrypted, and no key here opens it
    Q_PROPERTY(QString settings READ settings NOTIFY scriptChanged FINAL)
    Q_PROPERTY(QString fingerprint READ fingerprint NOTIFY scriptChanged FINAL)
    Q_PROPERTY(bool hasScript READ hasScript NOTIFY scriptChanged FINAL)
    Q_PROPERTY(updraft::quick_style::RowsModel* checks READ checks CONSTANT FINAL) // name, what, result, tone
    Q_PROPERTY(updraft::fleet_ui::OutputFeed* feed READ feed CONSTANT FINAL)
public:
    enum Kind
    {
        Scripts,
        Everything
    };
    Q_ENUM(Kind)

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
        Script,
        Output,
        Checks
    };
    Q_ENUM(Tab)
    static constexpr int kPollMs = 5000;
    explicit ScriptsDesk(ConsoleCore* core, QObject* parent = nullptr);
    void setShown(bool on);                    // the page is on screen
    void empty();                              // somebody else signs in: nothing of it stays
    void showMachines(const QStringList& ids); // none: all

    RowsModel* list() { return &m_list; }

    QString cursor() const { return m_cursor; }

    int chosen() const { return int(m_chosen.size()); }

    int kind() const { return m_kind; }

    void setKind(int kind);

    QString search() const { return m_search; }

    void setSearch(const QString& s);
    QStringList machines() const;
    int machine() const;
    void setMachine(int index);
    int state() const;
    QString title() const;
    QString words() const;
    QString stale() const;

    QString kept() const { return m_kept; }

    QString name() const;
    QString status() const;
    int tone() const;
    QString about() const;
    QVariantList acts() const;
    QString actsNote() const;
    QString whyNot() const;

    int tab() const { return m_tab; }

    void setTab(int tab);

    QString script() const { return QString::fromUtf8(m_body); }

    QString language() const { return m_language; }

    QString noScript() const { return m_noScript; }

    QString source() const { return ScriptOrigin::text(m_source); }

    int sourceTone() const;

    QString sealNote() const { return OutputFeed::sealNoteOf(m_sealed, m_tried); }

    int sealTone() const { return int(OutputFeed::sealToneOf(m_sealed)); }

    bool locked() const { return m_sealed == u"no-key"; }

    QString settings() const { return m_settings; }

    QString fingerprint() const;

    bool hasScript() const { return m_source != ScriptOrigin::Source::None && !m_body.isEmpty(); }

    RowsModel* checks() { return &m_checks; }

    OutputFeed* feed() { return &m_feed; }

    static QString keyOf(const QJsonObject& job)
    {
        return job.value(u"command").toString() + u'/' + job.value(u"machine").toString();
    }

    static QString settingsText(const fleet::Script& s); // "Bash, arguments: --all, time limit 30 min"
    static QList<QVariantMap> checkRows(const fleet::Script& script,
                                        const QJsonObject& job); // what was not reported is not known, never passed
    void showScript(const QJsonObject& answer, const std::optional<ApprovedScripts::Entry>& approvedHere);

    Q_INVOKABLE void pick(const QString& key); // with Shift up to this one, with Ctrl or ⌘ this one too
    Q_INVOKABLE void choose(const QString& key);
    Q_INVOKABLE void toggle(const QString& key);
    Q_INVOKABLE void extendTo(const QString& key);
    Q_INVOKABLE void chooseAll();

    Q_INVOKABLE void retry() { fetch(); }

    Q_INVOKABLE void clearFilters();
    Q_INVOKABLE void act(int op);
    Q_INVOKABLE void showResults();
    Q_INVOKABLE void newScript();
    Q_INVOKABLE void edit();

signals:
    void changed();
    void scriptChanged();

private:
    QString nameOf(const QString& machine) const;
    QList<QJsonObject> jobs() const; // those chosen
    QJsonObject job() const;         // the only one chosen
    void put(const QSet<QString>& keys, const QString& cursor);
    void watch();
    void fetch();
    void take(int status, const QJsonObject& body);
    void rebuild();
    QVariantMap rowOf(const QJsonObject& listed) const;
    void moveToChosen(const QList<QVariantMap>& rows); // the cursor, to the first one that is chosen
    void follow();
    void poll();
    void forgetScript();
    void fetchScript();
    void fillChecks();

    ConsoleCore* m_core;
    LiveTimer m_timer;
    OutputFeed m_feed;
    RowsModel m_list;
    RowsModel m_checks;
    QJsonArray m_jobs;
    QDateTime m_asOf; // when the server sent them
    QSet<QString> m_chosen;
    QString m_cursor;
    QString m_anchor;
    QStringList m_machines; // only these
    QString m_kept;
    QString m_problem;
    QString m_search;
    int m_kind = Scripts;
    int m_tab = Script;
    // m_tried: keys were added since
    bool m_onScreen = false;
    bool m_known = false;
    bool m_gotScript = false;
    bool m_tried = false;
    // answers about something else are dropped
    int m_round = 0;
    int m_scriptRound = 0;
    QString m_command; // whose script is shown
    QByteArray m_body;
    QString m_language;
    QString m_noScript;
    QString m_settings;
    QString m_sealed;
    fleet::Script m_whole;
    ScriptOrigin::Source m_source = ScriptOrigin::Source::None;
};

} // namespace updraft::fleet_ui
