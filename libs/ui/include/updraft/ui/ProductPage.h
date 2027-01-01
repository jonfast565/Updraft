// +--------------------------------------------------------------------------------------------------+
// | File:        ProductPage.h                                                                       |
// | Description: What the window says about the selected product or piece of work, and what can be   |
// |              done with it.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ui/Export.h"
#include "updraft/ui/ProductView.h"
#include "updraft/ui/UpdatesModel.h"

#include <QDateTime>
#include <QObject>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

namespace updraft::ui
{

// What the window says about the selected product or piece of work, and what can be done with it. Whatever needs an
// answer first is begun (begin), which fixes what it is about, and then confirmed: the selection may have moved on by
// then.
class UPDRAFT_UI_EXPORT ProductPage : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by AgentDesk")
    Q_PROPERTY(bool empty READ empty NOTIFY changed FINAL)
    Q_PROPERTY(bool product READ isProduct NOTIFY changed FINAL)
    Q_PROPERTY(QString name READ name NOTIFY changed FINAL)
    Q_PROPERTY(int hue READ hue NOTIFY changed FINAL)
    Q_PROPERTY(QString state READ state NOTIFY changed FINAL)
    Q_PROPERTY(int tone READ tone NOTIFY changed FINAL)
    Q_PROPERTY(QString from READ from NOTIFY changed FINAL) // the way the versions go; `to` is "" when it goes nowhere
    Q_PROPERTY(QString to READ to NOTIFY changed FINAL)
    Q_PROPERTY(QString info READ info NOTIFY changed FINAL)
    Q_PROPERTY(QString notes READ notes NOTIFY changed FINAL)
    Q_PROPERTY(bool hasNotes READ asks NOTIFY changed FINAL)
    Q_PROPERTY(QString channel READ channel NOTIFY changed FINAL)
    // the main button and the two beside it
    Q_PROPERTY(QString mainText READ mainText NOTIFY changed FINAL) // "" when there is nothing to do
    Q_PROPERTY(bool open READ open NOTIFY changed FINAL)            // it can be decided now
    Q_PROPERTY(bool canWait READ canWait NOTIFY changed FINAL)
    Q_PROPERTY(bool offersWindow READ offersWindow NOTIFY changed FINAL)
    Q_PROPERTY(bool canSkip READ asks NOTIFY changed FINAL)
    // the menu
    Q_PROPERTY(QString rollBackText READ rollBackText NOTIFY changed FINAL)
    Q_PROPERTY(QString rollBackHeld READ rollBackHeld NOTIFY changed FINAL)
    Q_PROPERTY(QString channelHeld READ channelHeld NOTIFY changed FINAL)
    Q_PROPERTY(bool canRepair READ canRepair NOTIFY changed FINAL)
    Q_PROPERTY(bool canChange READ canChange NOTIFY changed FINAL)
    // while it is worked on
    Q_PROPERTY(bool working READ working NOTIFY changed FINAL)
    Q_PROPERTY(bool files READ isFiles NOTIFY changed FINAL)       // an operation with files
    Q_PROPERTY(double progress READ progress NOTIFY changed FINAL) // -1 when it is not known
    Q_PROPERTY(double overall READ overall NOTIFY changed
                   FINAL) // of all the installs in the queue, -1 when it is the only one
    Q_PROPERTY(QString overallLine READ overallLine NOTIFY changed FINAL)
    Q_PROPERTY(QString line READ line NOTIFY changed FINAL)
    Q_PROPERTY(bool holding READ holding NOTIFY changed FINAL)
    Q_PROPERTY(bool canPause READ canPause NOTIFY changed FINAL)
    Q_PROPERTY(bool canResume READ canResume NOTIFY changed FINAL)
    Q_PROPERTY(bool canStop READ canStop NOTIFY changed FINAL)
    Q_PROPERTY(QString log READ log NOTIFY changed FINAL) // of the selected product's install
    // the question that was begun
    Q_PROPERTY(updraft::ui::ProductPage::Matter matter READ matter NOTIFY asked FINAL)
    Q_PROPERTY(QString question READ question NOTIFY asked FINAL)
    Q_PROPERTY(QString consequence READ consequence NOTIFY asked FINAL)
    Q_PROPERTY(QString verb READ verb NOTIFY asked FINAL)
public:
    enum Matter
    {
        Nothing,
        RollBack,
        Skip,
        Stop,
        Later,
        Channel
    };
    Q_ENUM(Matter)
    ProductPage(QtAgentClient* agent, UpdatesModel* updates, QObject* parent = nullptr);

    bool empty() const { return !isProduct() && m_work.isEmpty(); }

    bool isFiles() const { return m_work.value(u"kind").toString() == u"files"; }

    bool isProduct() const { return !m_product.empty(); }

    QString name() const { return isProduct() ? m_product.name() : m_work.isEmpty() ? QString() : m_name; }

    int hue() const;
    QString state() const;
    int tone() const;
    QString from() const;
    QString to() const;
    QString info() const;

    QString notes() const { return m_product.pending().value(u"notes").toString(); }

    QString channel() const { return m_product.channel(); }

    bool asks() const { return isProduct() && !working() && m_product.asks(); }

    QString mainText() const;
    bool open() const;
    bool canWait() const;
    bool offersWindow() const;
    QString rollBackText() const;
    QString rollBackHeld() const;
    QString channelHeld() const;
    bool canRepair() const;
    bool canChange() const;

    bool working() const { return !m_work.isEmpty(); }

    double progress() const;
    double overall() const;
    QString overallLine() const;
    QString line() const;
    bool holding() const;
    bool canPause() const;
    bool canResume() const;
    bool canStop() const;

    QString log() const { return isProduct() && m_logOf == name() ? m_log.join(u'\n') : QString(); }

    Matter matter() const { return m_question.matter; }

    QString question() const { return m_question.title; }

    QString consequence() const { return m_question.words; }

    QString verb() const { return m_question.verb; }

    Q_INVOKABLE void act(); // the main button
    Q_INVOKABLE void installInWindow();
    Q_INVOKABLE void repair();
    Q_INVOKABLE void change();
    Q_INVOKABLE void pause();
    Q_INVOKABLE void resume();
    Q_INVOKABLE void begin(updraft::ui::ProductPage::Matter matter);
    Q_INVOKABLE void confirm(); // RollBack, Skip and Stop
    Q_INVOKABLE void forget();
    // Later: a day of days() and a time as typed
    Q_INVOKABLE QStringList days() const;
    Q_INVOKABLE int suggestedDay() const;
    Q_INVOKABLE QString suggestedTime() const;
    Q_INVOKABLE QString timeProblem(int day, const QString& time) const;
    Q_INVOKABLE void installAt(int day, const QString& time);
    // Channel: one of channels(), or typed
    Q_INVOKABLE QStringList channels() const;
    Q_INVOKABLE QString channelProblem(const QString& channel) const; // "" when it can be changed to this one
    Q_INVOKABLE void changeChannel(const QString& channel);

signals:
    void changed();
    void asked(); // a question was begun, or is over
    void setupFailed(const QString& product);

private:
    struct Question
    {
        Matter matter = Nothing;
        QString title;
        QString words;
        QString verb;
        ProductView product;
        QJsonObject work;
    };

    using Send = void (ProductPage::*)(const Question&);
    bool mayBegin(Matter matter) const;
    Question questionFor(Matter matter) const;
    void refresh();
    void follow(); // the running install's log
    bool wait();   // a click went to the agent: nothing more until it answers
    void approve(const ProductView& p, const QString& when);
    void control(const QString& op, const QJsonObject& work);
    void sendRollBack(const Question& q);
    void sendSkip(const Question& q);
    void sendStop(const Question& q);
    QString releaseInfo() const;
    static QDateTime moment(int day, const QString& time);
    QDateTime suggested() const;

    QtAgentClient* m_agent;
    UpdatesModel* m_updates;
    ProductView m_product;
    QJsonObject m_work;
    QString m_name; // of work that is no product's
    Question m_question;
    QStringList m_log; // the last install's, and whose it was
    QString m_logOf;
    int m_job = -1;
    // the time left keeps moving between two progress events
    QTimer m_waiting;
    QTimer m_tick;
};

} // namespace updraft::ui
