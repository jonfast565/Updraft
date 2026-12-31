// +--------------------------------------------------------------------------------------------------+
// | File:        ComplianceDesk.h                                                                    |
// | Description: The compliance rules: which one is chosen, the machines that fail it or are allowed |
// |              to, how it went by day, and what can be done about it.                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/console_core/ConsoleCore.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/fleet_forms/RowsModel.h"
#include "updraft/fleet_forms/RuleForm.h"
#include "updraft/fleet_forms/SureQuestion.h"
#include "updraft/fleet_ui/ExceptionForm.h"
#include "updraft/fleet_ui/Export.h"
#include "updraft/keys/State.h"

#include <QSet>

namespace updraft::fleet_ui
{

// The compliance rules: which one is chosen, the machines that fail it or are allowed to, how it went by day, and what
// can be done about it. An action on machines is for those ticked, or for all that are listed when none is.
class UPDRAFT_FLEET_UI_EXPORT ComplianceDesk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by ConsoleDesk")
    Q_PROPERTY(updraft::quick_style::RowsModel* list READ list CONSTANT FINAL) // text, line, tone, rate
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY changed FINAL)
    Q_PROPERTY(QString chosen READ chosen WRITE choose NOTIFY changed FINAL)
    Q_PROPERTY(int state READ state NOTIFY changed FINAL)
    Q_PROPERTY(QString title READ title NOTIFY changed FINAL) // in place of the rules
    Q_PROPERTY(QString words READ words NOTIFY changed FINAL)
    Q_PROPERTY(QString name READ name NOTIFY changed FINAL)           // of the chosen rule
    Q_PROPERTY(QString condition READ condition NOTIFY changed FINAL) // in the rule language
    Q_PROPERTY(QString counts READ counts NOTIFY changed FINAL)
    Q_PROPERTY(int view READ view WRITE setView NOTIFY changed FINAL)
    Q_PROPERTY(QStringList views READ views NOTIFY changed FINAL)                    // with how many
    Q_PROPERTY(updraft::quick_style::RowsModel* failing READ failing CONSTANT FINAL) // text, line, end, ticked
    Q_PROPERTY(updraft::quick_style::RowsModel* excepted READ excepted CONSTANT FINAL)
    Q_PROPERTY(QVariantList points READ points NOTIFY changed FINAL)
    Q_PROPERTY(updraft::quick_style::RowsModel* days READ days CONSTANT FINAL) // name, value: newest first
    Q_PROPERTY(QString historyWords READ historyWords NOTIFY changed FINAL)    // in place of the line
    Q_PROPERTY(bool fixable READ fixable NOTIFY changed FINAL)
    Q_PROPERTY(QString fixText READ fixText NOTIFY changed FINAL)
    Q_PROPERTY(QString sendText READ sendText NOTIFY changed FINAL)
    Q_PROPERTY(QString exceptText READ exceptText NOTIFY changed FINAL)
    Q_PROPERTY(QString endText READ endText NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNot READ whyNot NOTIFY changed FINAL)       // the role doesn't allow changes
    Q_PROPERTY(QString whyNotAct READ whyNotAct NOTIFY changed FINAL) // nobody fails
    Q_PROPERTY(QString whyNotExcept READ whyNotExcept NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNotEnd READ whyNotEnd NOTIFY changed FINAL)
    Q_PROPERTY(updraft::fleet_ui::RuleForm* form READ form CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::ExceptionForm* exception READ exception CONSTANT FINAL)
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

    enum View
    {
        Failing,
        Excepted,
        History
    };
    Q_ENUM(View)

    enum File
    {
        ImportFile,
        RulesFile,
        ResultsFile
    };

    using Ask = SureQuestion::Ask;
    static constexpr qint64 kMaxImport = 4 * 1024 * 1024;
    explicit ComplianceDesk(ConsoleCore* core, QObject* parent = nullptr);

    void setAsk(Ask ask) { m_ask = std::move(ask); }

    void setAskPath(std::function<QString(File)> ask) { m_askPath = std::move(ask); }

    void empty(); // somebody else signs in

    RowsModel* list() { return &m_list; }

    RowsModel* failing() { return &m_failing; }

    RowsModel* excepted() { return &m_excepted; }

    RowsModel* days() { return &m_days; }

    RuleForm* form() { return &m_form; }

    ExceptionForm* exception() { return &m_exception; }

    QString search() const { return m_search; }

    void setSearch(const QString& s);

    QString chosen() const { return m_chosen; }

    void choose(const QString& rule);
    int state() const;
    QString title() const;
    QString words() const;

    QString name() const { return result().value(u"title").toString(); }

    QString condition() const;
    QString counts() const;

    int view() const { return m_view; }

    void setView(int view);
    QStringList views() const;

    QVariantList points() const { return m_points; }

    QString historyWords() const;

    bool fixable() const { return rule().contains(u"fix"); }

    QString fixText() const;
    QString sendText() const;
    QString exceptText() const;
    QString endText() const;
    QString whyNot() const;
    QString whyNotAct() const;
    QString whyNotExcept() const;
    QString whyNotEnd() const;

    Q_INVOKABLE void tick(const QString& machine); // in the list that is shown
    Q_INVOKABLE void add();
    Q_INVOKABLE void edit();
    Q_INVOKABLE void remove();
    Q_INVOKABLE void runFix();
    Q_INVOKABLE void send();
    Q_INVOKABLE void except();
    Q_INVOKABLE void endException();
    Q_INVOKABLE void importRules();
    Q_INVOKABLE void exportRules();
    Q_INVOKABLE void exportResults();
    Q_INVOKABLE void copyRules();

    Q_INVOKABLE void retry() { m_core->client()->refresh(); }

    static std::optional<QJsonArray> readRules(const QByteArray& file,
                                               QString* why); // {"rules": [...]} or the rule language
    // Theirs with ours put in by id. A rule that comes without a fix keeps the one it had.
    static QJsonArray merged(const QJsonArray& theirs, const QJsonArray& ours, int* replaced);

    Q_INVOKABLE void openMachine(const QString& id) { emit machineWanted(id); }

signals:
    void changed();
    void machineWanted(const QString& id);

private:
    static QString count(qsizetype n) { return n == 1 ? tr("1 machine") : tr("%1 machines").arg(n); }

    static QStringList keys(const RowsModel& rows);
    static std::optional<QJsonArray> rulesOfJson(const base::Json& json, QString* why);
    static std::optional<QJsonArray> rulesOfText(const QByteArray& file, QString* why); // in the rule language
    static void keepActions(const QJsonObject& old, QJsonObject* mine);                 // that `mine` doesn't have
    void refresh();
    void show();
    static QVariantMap resultRow(const QJsonObject& object); // of a rule, as the server judged it
    void showMachines();
    void loadHistory();
    void putDays(const QJsonArray& days);
    void openForm(const QJsonObject& rule);
    QJsonObject result() const;  // of the chosen rule, as the server judged it
    QJsonObject rule() const;    // itself
    QStringList targets() const; // those ticked, or all that fail
    QStringList ticked(const QSet<QString>& set, const RowsModel& rows) const;
    QString names(const QStringList& machines) const;
    ConsoleCore* m_core;
    Ask m_ask;
    std::function<QString(File)> m_askPath;
    RowsModel m_list;
    RowsModel m_failing;
    RowsModel m_excepted;
    RowsModel m_days;
    RuleForm m_form;
    ExceptionForm m_exception;
    QJsonArray m_results;
    QVariantList m_points;
    QString m_search;
    QString m_chosen;
    QSet<QString> m_tickedFailing;
    QSet<QString> m_tickedExcepted;
    int m_view = Failing;
    bool m_got = false;
    bool m_gotDays = false;
};

} // namespace updraft::fleet_ui
