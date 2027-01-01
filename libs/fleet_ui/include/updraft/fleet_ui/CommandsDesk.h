// +--------------------------------------------------------------------------------------------------+
// | File:        CommandsDesk.h                                                                      |
// | Description: The commands that were sent, and those waiting for a second person: which one is    |
// |              chosen, how it went, and what can be done with it.                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/console_core/DraftWatcher.h"
#include "updraft/fleet/CommandReview.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/fleet_forms/RowsModel.h"
#include "updraft/fleet_forms/SureQuestion.h"
#include "updraft/fleet_ui/CommandOutput.h"
#include "updraft/fleet_ui/Export.h"
#include "updraft/keys/State.h"
#include "updraft/session_ui/TransfersDesk.h"
#include "updraft/ui_style/Theme.h"

#include <QObject>

namespace updraft::fleet_ui
{

class ConsoleCore;

// The commands that were sent, and those waiting for a second person: which one is chosen, how it went, and what can be
// done with it. Looking and saving results are for every role; sending is not.
class UPDRAFT_FLEET_UI_EXPORT CommandsDesk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by RolloutsDesk")
    Q_PROPERTY(int state READ state NOTIFY changed FINAL)
    Q_PROPERTY(QString emptyTitle READ emptyTitle NOTIFY changed FINAL) // in place of the rows
    Q_PROPERTY(QString emptyWords READ emptyWords NOTIFY changed FINAL)
    Q_PROPERTY(updraft::quick_style::RowsModel* list READ list CONSTANT FINAL)   // text, line, tone, when
    Q_PROPERTY(updraft::quick_style::RowsModel* facts READ facts CONSTANT FINAL) // name, value
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY changed FINAL)
    Q_PROPERTY(bool searching READ searching NOTIFY changed FINAL) // there is something to search
    Q_PROPERTY(QString chosen READ chosen WRITE choose NOTIFY changed FINAL)
    Q_PROPERTY(QString title READ title NOTIFY changed FINAL)
    Q_PROPERTY(QString status READ status NOTIFY changed FINAL)
    Q_PROPERTY(int tone READ tone NOTIFY changed FINAL)
    Q_PROPERTY(QString caution READ caution NOTIFY changed FINAL) // it fails on many
    Q_PROPERTY(QString kept READ kept NOTIFY changed FINAL)
    Q_PROPERTY(bool mayRepeat READ mayRepeat NOTIFY changed FINAL)
    Q_PROPERTY(bool mayRetry READ mayRetry NOTIFY changed FINAL)
    Q_PROPERTY(bool mayRollBack READ mayRollBack NOTIFY changed FINAL)
    Q_PROPERTY(bool hasSchedule READ hasSchedule NOTIFY changed FINAL) // it runs by itself: the page Schedules has more
    Q_PROPERTY(updraft::fleet_ui::CommandOutput* output READ output CONSTANT FINAL) // what its machines printed
    Q_PROPERTY(bool hasOutput READ hasOutput NOTIFY changed FINAL)
    Q_PROPERTY(updraft::fleet_ui::TransfersDesk* transfers READ transfers CONSTANT FINAL) // what its machines do
    Q_PROPERTY(bool hasTransfers READ hasTransfers NOTIFY changed FINAL)
    Q_PROPERTY(bool automatic READ automatic NOTIFY changed FINAL)                   // no person approved it
    Q_PROPERTY(QString whyNot READ whyNot NOTIFY changed FINAL)                      // the role doesn't allow sending
    Q_PROPERTY(updraft::quick_style::RowsModel* waiting READ waiting CONSTANT FINAL) // text, line, tone
    Q_PROPERTY(updraft::quick_style::RowsModel* waitingFacts READ waitingFacts CONSTANT FINAL)
    Q_PROPERTY(QString chosenWaiting READ chosenWaiting WRITE chooseWaiting NOTIFY changed FINAL)
    Q_PROPERTY(QString waitingTitle READ waitingTitle NOTIFY changed FINAL)
    Q_PROPERTY(QString waitingLine READ waitingLine NOTIFY changed FINAL)
    Q_PROPERTY(int waitingTone READ waitingTone NOTIFY changed FINAL)
    Q_PROPERTY(bool drafted READ drafted NOTIFY changed FINAL) // the chosen one is a draft: nobody has approved it
    Q_PROPERTY(QString draftReason READ draftReason NOTIFY changed FINAL)
    Q_PROPERTY(QString draftCaution READ draftCaution NOTIFY changed FINAL)
    Q_PROPERTY(QVariantList draftTexts READ draftTexts NOTIFY changed FINAL) // [{name, text}], in full
    Q_PROPERTY(QString whyNotApprove READ whyNotApprove NOTIFY changed FINAL)
    Q_PROPERTY(QString waitingNote READ waitingNote NOTIFY changed FINAL)
public:
    enum ListState
    {
        Shown,
        Loading,
        Empty,
        NoMatch,
        Failed
    };
    Q_ENUM(ListState)
    explicit CommandsDesk(ConsoleCore* core, QObject* parent = nullptr);

    struct State
    {
        QString text;
        ui_style::Tone tone;
    };

    static State stateOf(const QJsonObject& command, int targeted);
    static QString progress(const QJsonObject& command, int targeted); // "28 of 40 finished", "" once all are
    static QString whom(const QJsonObject& command, const QJsonArray& machines);

    int state() const;
    QString emptyTitle() const;
    QString emptyWords() const;

    RowsModel* list() { return &m_list; }

    RowsModel* facts() { return &m_facts; }

    QString search() const { return m_search; }

    void setSearch(const QString& s);

    bool searching() const { return !m_search.isEmpty() || m_list.count() > 0; }

    QString chosen() const { return m_chosen; }

    void choose(const QString& id);
    QString title() const;
    QString status() const;
    int tone() const;
    QString caution() const;
    QString kept() const;
    bool mayRepeat() const;
    bool mayRetry() const;
    bool mayRollBack() const;

    bool hasSchedule() const { return command().value(u"schedule").isObject(); }

    CommandOutput* output() { return &m_output; }

    bool hasOutput() const { return CommandOutput::has(command().value(u"action").toString()); }

    TransfersDesk* transfers() { return &m_transfers; }

    bool hasTransfers() const { return command().value(u"action").toString() == u"file-job"; }

    bool automatic() const { return command().value(u"automatic").isObject(); }

    Q_INVOKABLE void stopAutomation();
    void setShown(bool on); // they are on screen
    QString whyNot() const;

    RowsModel* waiting() { return &m_waiting; }

    RowsModel* waitingFacts() { return &m_waitingFacts; }

    QString chosenWaiting() const { return m_chosenWaiting; }

    void chooseWaiting(const QString& id);
    QString waitingTitle() const;
    QString waitingLine() const;
    int waitingTone() const;
    QString waitingNote() const;

    bool drafted() const { return draft() != nullptr; }

    QString draftReason() const;
    QString draftCaution() const;
    QVariantList draftTexts() const;
    QString whyNotApprove() const;

    void setAsk(SureQuestion::Ask ask) { m_ask = std::move(ask); }

    Q_INVOKABLE void retry();

    Q_INVOKABLE void showResults();

    Q_INVOKABLE void showSchedule()
    {
        if (hasSchedule())
        {
            emit scheduleAsked(m_chosen);
        }
    }

    Q_INVOKABLE void sendAgain();
    Q_INVOKABLE void retryFailed();
    Q_INVOKABLE void askToRollBack();
    Q_INVOKABLE void review();
    Q_INVOKABLE void approveDraft();
    Q_INVOKABLE void denyDraft();

signals:
    void changed();
    void scheduleAsked(const QString& id);

private:
    QJsonObject command() const;
    State state(const QJsonObject& c) const;
    const fleet::CommandReview* pendingOne() const;

    const DraftWatcher::Draft* draft() const;

    void putDraftFacts(const DraftWatcher::Draft& draft);
    void refresh();
    void putFacts(const QJsonObject& command);
    void refreshWaiting();
    static QVariantMap reviewRow(const fleet::CommandReview& r, base::TimePoint now);
    ConsoleCore* m_core;
    RowsModel m_list;
    RowsModel m_facts;
    RowsModel m_waiting;
    RowsModel m_waitingFacts;
    CommandOutput m_output;
    TransfersDesk m_transfers;
    QString m_chosen;
    QString m_chosenWaiting;
    QString m_search;
    bool m_shown = false;
    SureQuestion::Ask m_ask;
};

} // namespace updraft::fleet_ui
