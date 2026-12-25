#pragma once
#include "updraft/fleet_ui/CommandOutput.h"
#include "updraft/fleet_ui/ConsoleCore.h"
#include "updraft/fleet_ui/RowsModel.h"

namespace updraft::fleet_ui {

// The commands that were sent, and those waiting for a second person: which one is chosen, how it went, and what can be
// done with it. Looking and saving results are for every role; sending is not.
class UPDRAFT_FLEET_UI_EXPORT CommandsDesk : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by RolloutsDesk")
    Q_PROPERTY(int state READ state NOTIFY changed FINAL)
    Q_PROPERTY(QString emptyTitle READ emptyTitle NOTIFY changed FINAL)           // in place of the rows
    Q_PROPERTY(QString emptyWords READ emptyWords NOTIFY changed FINAL)
    Q_PROPERTY(updraft::fleet_ui::RowsModel *list READ list CONSTANT FINAL)       // text, line, tone, when
    Q_PROPERTY(updraft::fleet_ui::RowsModel *facts READ facts CONSTANT FINAL)     // name, value
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY changed FINAL)
    Q_PROPERTY(bool searching READ searching NOTIFY changed FINAL)                // there is something to search
    Q_PROPERTY(QString chosen READ chosen WRITE choose NOTIFY changed FINAL)
    Q_PROPERTY(QString title READ title NOTIFY changed FINAL)
    Q_PROPERTY(QString status READ status NOTIFY changed FINAL)
    Q_PROPERTY(int tone READ tone NOTIFY changed FINAL)
    Q_PROPERTY(QString caution READ caution NOTIFY changed FINAL)                 // it fails on many
    Q_PROPERTY(QString kept READ kept NOTIFY changed FINAL)
    Q_PROPERTY(bool mayRepeat READ mayRepeat NOTIFY changed FINAL)
    Q_PROPERTY(bool mayRetry READ mayRetry NOTIFY changed FINAL)
    Q_PROPERTY(bool mayRollBack READ mayRollBack NOTIFY changed FINAL)
    Q_PROPERTY(updraft::fleet_ui::CommandOutput *output READ output CONSTANT FINAL)   // what its machines printed
    Q_PROPERTY(bool hasOutput READ hasOutput NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNot READ whyNot NOTIFY changed FINAL)                   // the role doesn't allow sending
    Q_PROPERTY(updraft::fleet_ui::RowsModel *waiting READ waiting CONSTANT FINAL) // text, line, tone
    Q_PROPERTY(updraft::fleet_ui::RowsModel *waitingFacts READ waitingFacts CONSTANT FINAL)
    Q_PROPERTY(QString chosenWaiting READ chosenWaiting WRITE chooseWaiting NOTIFY changed FINAL)
    Q_PROPERTY(QString waitingTitle READ waitingTitle NOTIFY changed FINAL)
    Q_PROPERTY(QString waitingLine READ waitingLine NOTIFY changed FINAL)
    Q_PROPERTY(int waitingTone READ waitingTone NOTIFY changed FINAL)
    Q_PROPERTY(QString waitingNote READ waitingNote NOTIFY changed FINAL)
public:
    enum ListState { Shown, Loading, Empty, NoMatch, Failed };
    Q_ENUM(ListState)
    explicit CommandsDesk(ConsoleCore *core, QObject *parent = nullptr);
    struct State { QString text; ui_style::Tone tone; };
    static State stateOf(const QJsonObject &command, int targeted);
    static QString progress(const QJsonObject &command, int targeted);            // "28 of 40" that are done with it, "" once all are
    static QString whom(const QJsonObject &command, const QJsonArray &machines);

    int state() const;
    QString emptyTitle() const;
    QString emptyWords() const;
    RowsModel *list() { return &m_list; }
    RowsModel *facts() { return &m_facts; }
    QString search() const { return m_search; }
    void setSearch(const QString &s);
    bool searching() const { return !m_search.isEmpty() || m_list.count() > 0; }
    QString chosen() const { return m_chosen; }
    void choose(const QString &id);
    QString title() const;
    QString status() const;
    int tone() const;
    QString caution() const;
    QString kept() const;
    bool mayRepeat() const;
    bool mayRetry() const;
    bool mayRollBack() const;
    CommandOutput *output() { return &m_output; }
    bool hasOutput() const { return CommandOutput::has(command().value(u"action").toString()); }
    void setShown(bool on);                                                       // they are on screen
    QString whyNot() const;
    RowsModel *waiting() { return &m_waiting; }
    RowsModel *waitingFacts() { return &m_waitingFacts; }
    QString chosenWaiting() const { return m_chosenWaiting; }
    void chooseWaiting(const QString &id);
    QString waitingTitle() const;
    QString waitingLine() const;
    int waitingTone() const;
    QString waitingNote() const;

    Q_INVOKABLE void retry() { m_core->client()->refresh(); }
    Q_INVOKABLE void showResults();
    Q_INVOKABLE void sendAgain();
    Q_INVOKABLE void retryFailed();
    Q_INVOKABLE void askToRollBack();
    Q_INVOKABLE void review();

signals:
    void changed();

private:
    QJsonObject command() const;
    State state(const QJsonObject &c) const;
    const fleet::CommandReview *pendingOne() const;
    void refresh();
    void putFacts(const QJsonObject &command);
    void refreshWaiting();
    ConsoleCore *m_core;
    RowsModel m_list, m_facts, m_waiting, m_waitingFacts;
    CommandOutput m_output;
    QString m_chosen, m_chosenWaiting, m_search;
    bool m_shown = false;
};

} // namespace updraft::fleet_ui
