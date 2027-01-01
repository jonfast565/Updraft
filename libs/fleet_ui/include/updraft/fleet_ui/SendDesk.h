// +--------------------------------------------------------------------------------------------------+
// | File:        SendDesk.h                                                                          |
// | Description: Sending an approved command, in three steps: what it does, who it is for, and a     |
// |              review.                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/console_core/CommandSender.h"
#include "updraft/console_core/SendWish.h"
#include "updraft/fleet/CommandAction.h"
#include "updraft/fleet_forms/PrivateScripts.h"
#include "updraft/fleet_forms/PushPlanner.h"
#include "updraft/fleet_forms/SendForm.h"
#include "updraft/fleet_forms/TargetModel.h"
#include "updraft/fleet_ui/Export.h"
#include "updraft/packager_ui/KeyModel.h"

#include <QObject>
#include <QSettings>
#include <QVariantList>

#include <memory>

namespace updraft::fleet_ui
{

class ConsoleCore;
class ParcelPost;

// Sending an approved command, in three steps: what it does, who it is for, and a review. It gathers and checks; the
// core approves and sends. Nobody is chosen to start with, and a step that can't be left says why.
class UPDRAFT_FLEET_UI_EXPORT SendDesk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by ConsoleDesk")
    Q_PROPERTY(int step READ step NOTIFY changed FINAL)
    Q_PROPERTY(QVariantList actions READ actions CONSTANT FINAL)            // [{key, group, text}]
    Q_PROPERTY(QStringList actionWhys READ actionWhys NOTIFY changed FINAL) // beside each: why nobody meant can do it
    Q_PROPERTY(QString action READ action WRITE setAction NOTIFY changed FINAL) // a key of `actions`
    Q_PROPERTY(updraft::fleet_ui::SendForm* form READ form NOTIFY changed FINAL)
    Q_PROPERTY(updraft::fleet_ui::TargetModel* target READ target CONSTANT FINAL)
    Q_PROPERTY(updraft::packager_ui::KeyModel* key READ key CONSTANT FINAL)
    Q_PROPERTY(QString whyNot READ whyNot NOTIFY changed FINAL)          // the step can't be left; "" when it can
    Q_PROPERTY(QString reach READ reach NOTIFY changed FINAL)            // "3 machines will receive it, 1 offline"
    Q_PROPERTY(QVariantList refusals READ refusals NOTIFY changed FINAL) // [{machine, why}] known now
    Q_PROPERTY(QString sentence READ sentence NOTIFY changed FINAL)
    Q_PROPERTY(QString about READ about NOTIFY changed FINAL)
    Q_PROPERTY(QStringList cautions READ cautions NOTIFY changed FINAL)
    Q_PROPERTY(QStringList losses READ losses NOTIFY changed FINAL)
    Q_PROPERTY(bool understood READ understood WRITE setUnderstood NOTIFY changed FINAL)
    Q_PROPERTY(int mustCount READ mustCount NOTIFY changed FINAL) // the number to type, 0 for none
    Q_PROPERTY(QString counted READ counted WRITE setCounted NOTIFY changed FINAL)
    Q_PROPERTY(QStringList periods READ periods CONSTANT FINAL)
    Q_PROPERTY(int period READ period WRITE setPeriod NOTIFY changed FINAL)  // "Valid for", into periods
    Q_PROPERTY(bool second READ second WRITE setSecond NOTIFY changed FINAL) // it waits for a second signature
    Q_PROPERTY(bool secondNeeded READ secondNeeded NOTIFY changed FINAL)     // the fleet asks for it: no choice
    Q_PROPERTY(bool showResults READ showResults WRITE setShowResults NOTIFY changed FINAL)
    Q_PROPERTY(QString verb READ verb NOTIFY changed FINAL)
    Q_PROPERTY(QString missed READ missed NOTIFY changed FINAL) // machines that nothing can be encrypted for
    Q_PROPERTY(bool canLeaveOut READ canLeaveOut NOTIFY changed FINAL)
    Q_PROPERTY(bool leaveOut READ leaveOut WRITE setLeaveOut NOTIFY changed FINAL)
    Q_PROPERTY(bool sending READ sending NOTIFY changed FINAL)    // files of this computer, before the command
    Q_PROPERTY(double sent READ sent NOTIFY progressed FINAL)     // of them, -1: still counting
    Q_PROPERTY(QString problem READ problem NOTIFY changed FINAL) // why approving did not work
public:
    enum Step
    {
        What,
        For,
        Review
    };
    Q_ENUM(Step)

    using Request = SendWish;

    explicit SendDesk(ConsoleCore* core, QObject* parent = nullptr);
    ~SendDesk() override;

    void begin(const Request& r);

    template <class F>
    F* formOf() const
    {
        for (SendForm* f : m_forms)
        {
            if (auto* x = qobject_cast<F*>(f))
            {
                return x;
            }
        }

        return nullptr;
    }

    int step() const { return m_step; }

    QVariantList actions() const;
    QStringList actionWhys() const;
    QString action() const;
    void setAction(const QString& key);

    SendForm* form() const { return m_form; }

    TargetModel* target() { return &m_target; }

    packager_ui::KeyModel* key() { return &m_key; }

    QString whyNot() const;
    QString reach() const;
    QVariantList refusals() const;

    QString sentence() const { return m_form->sentence(); }

    QString about() const;
    QStringList cautions() const;

    QStringList losses() const { return m_form->losses(); }

    bool understood() const { return m_understood; }

    void setUnderstood(bool on);
    int mustCount() const;

    QString counted() const { return m_counted; }

    void setCounted(const QString& n);
    QStringList periods() const;
    int period() const;
    void setPeriod(int i);

    bool second() const { return m_second || secondNeeded(); }

    void setSecond(bool on);

    bool secondNeeded() const;

    bool showResults() const { return m_showResults; }

    void setShowResults(bool on);

    void saveView(QSettings& to) const { to.setValue("send/results", m_showResults); }

    void restoreView(const QSettings& from) { setShowResults(from.value("send/results").toBool()); }

    QString missed() const;
    bool canLeaveOut() const;

    bool leaveOut() const { return m_leaveOut; }

    void setLeaveOut(bool on);
    bool sending() const;
    double sent() const;
    QString verb() const;

    QString problem() const { return m_problem; }

    Q_INVOKABLE void next(); // the next step, or approves and sends
    Q_INVOKABLE void back();
    Q_INVOKABLE void goTo(int step); // an earlier one, or as far as nothing is missing
    Q_INVOKABLE void close();
    Q_INVOKABLE void stopSending(); // and stay at the review

signals:
    void changed();
    void progressed();
    void asked();    // show it
    void finished(); // put it away

private:
    struct Kind
    {
        fleet::CommandAction action;
        SendForm* form;
        const char* group;
        const char* text;
    };

    void addForm(SendForm* form, const QList<Kind>& kinds);
    void choose(fleet::CommandAction a);
    void edited();
    void know(const QJsonArray& machines);

    bool leaves(int step) const { return whyNotLeave(step).isEmpty(); }

    QString whyNotLeave(int step) const;
    QString whyNotApprove() const;
    PushPlan plan() const;
    QJsonArray meant() const; // the machines it is for, empty = not chosen yet
    static QString impossible(fleet::CommandAction a,
                              const QJsonArray& machines); // why none of these can do it; "" = one may
    PrivateScripts::Offer offer(bool leaveOut) const;
    QString whyNotPrivate() const;
    BuiltCommand build(const std::optional<SendForm::Parcel>& parcel = {}) const;
    void refuse(const QString& why);
    void send();
    void leaveFirst();
    void sendIt(const BuiltCommand& built);

    ConsoleCore* m_core;
    QJsonArray m_machines; // as they were when it was opened
    int m_round = 0;       // which opening of it an answer belongs to
    TargetModel m_target;
    packager_ui::KeyModel m_key;
    QList<SendForm*> m_forms;
    QList<Kind> m_kinds;
    SendForm* m_form = nullptr;
    int m_step = What;
    // the one chosen, and the form's own then
    int m_period = -1;
    int m_periodFor = 0;
    bool m_open = false;
    bool m_leaveOut = false;
    bool m_understood = false;
    bool m_second = false;
    bool m_showResults = false;
    QStringList m_lost; // what was acknowledged
    QString m_counted;
    QString m_problem;
    bool m_learning = false; // what machines report comes in: no edit
    std::unique_ptr<ParcelPost> m_post;
};

} // namespace updraft::fleet_ui
