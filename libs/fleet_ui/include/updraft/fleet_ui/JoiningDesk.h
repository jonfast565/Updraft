#pragma once
#include "updraft/fleet_ui/ConsoleCore.h"
#include "updraft/fleet_ui/JoinCodeForm.h"
#include "updraft/fleet_ui/RowsModel.h"

namespace updraft::fleet_ui {

// "Joining" on the Machines page without its window: which machines came in and whose keys a person is sure of, and the codes they come
// with. What it says about a key was checked on this computer (JoinDesk); the server's word alone never reads as "vouched for".
class UPDRAFT_FLEET_UI_EXPORT JoiningDesk : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by ConsoleDesk")
    Q_PROPERTY(updraft::fleet_ui::RowsModel *list READ list CONSTANT FINAL)       // group, text, line, end, tone
    Q_PROPERTY(updraft::fleet_ui::JoinCodeForm *form READ form CONSTANT FINAL)
    Q_PROPERTY(QString chosen READ chosen WRITE choose NOTIFY changed FINAL)
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY changed FINAL)
    Q_PROPERTY(int waiting READ waiting NOTIFY changed FINAL)                     // machines a person should look at
    Q_PROPERTY(int state READ state NOTIFY changed FINAL)
    Q_PROPERTY(QString title READ title NOTIFY changed FINAL)                     // in place of the list
    Q_PROPERTY(QString words READ words NOTIFY changed FINAL)
    Q_PROPERTY(QString note READ note NOTIFY changed FINAL)                       // the list is old, and why
    Q_PROPERTY(QString whyNotCode READ whyNotCode NOTIFY changed FINAL)
    Q_PROPERTY(int fitting READ fitting NOTIFY changed FINAL)
    Q_PROPERTY(QString vouchAllText READ vouchAllText NOTIFY changed FINAL)
    // the machine or the code that is chosen
    Q_PROPERTY(bool isMachine READ isMachine NOTIFY changed FINAL)
    Q_PROPERTY(QString name READ name NOTIFY changed FINAL)
    Q_PROPERTY(QString standing READ standing NOTIFY changed FINAL)
    Q_PROPERTY(int tone READ tone NOTIFY changed FINAL)
    Q_PROPERTY(QVariantList warnings READ warnings NOTIFY changed FINAL)          // [{text, tone}]
    Q_PROPERTY(QVariantList facts READ facts NOTIFY changed FINAL)                // [{name, value}]
    Q_PROPERTY(QString fingerprint READ fingerprint NOTIFY changed FINAL)         // of the key the server shows
    Q_PROPERTY(bool canVouch READ canVouch NOTIFY changed FINAL)
    Q_PROPERTY(bool compares READ compares NOTIFY changed FINAL)                  // a person has to compare it first
    Q_PROPERTY(QString whyNot READ whyNot NOTIFY changed FINAL)
    Q_PROPERTY(bool shutOut READ shutOut NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNotShut READ whyNotShut NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNotAgain READ whyNotAgain NOTIFY changed FINAL)
    // the question before a key is vouched for
    Q_PROPERTY(QString askedName READ askedName NOTIFY changed FINAL)
    Q_PROPERTY(QString askedPrint READ askedPrint NOTIFY changed FINAL)
    Q_PROPERTY(QString fingerprintLabel READ fingerprintLabel CONSTANT FINAL)
    Q_PROPERTY(QString given READ given WRITE setGiven NOTIFY changed FINAL)
    Q_PROPERTY(QString givenProblem READ givenProblem NOTIFY changed FINAL)
    Q_PROPERTY(bool same READ same NOTIFY changed FINAL)
public:
    enum State { Shown, Loading, Failed, Empty, NoMatch, NotAllowed };
    Q_ENUM(State)
    explicit JoiningDesk(ConsoleCore *core, QObject *parent = nullptr);
    void setAsk(SureQuestion::Ask ask) { m_ask = std::move(ask); }
    void setShown(bool shown);                                                    // it is looked at: kept up to date
    void empty();

    RowsModel *list() { return &m_list; }
    JoinCodeForm *form() { return &m_form; }
    QString chosen() const { return m_chosen; }
    void choose(const QString &key);
    QString search() const { return m_search; }
    void setSearch(const QString &search);
    int waiting() const { return desk()->waiting(); }
    int state() const;
    QString title() const;
    QString words() const;
    QString note() const { return state() == Shown || state() == NoMatch ? desk()->problem() : QString(); }
    QString whyNotCode() const { return why("operator"); }
    int fitting() const { return int(desk()->fitting().size()); }
    QString vouchAllText() const { return tr("Vouch for %1 that joined with your codes").arg(fitting()); }

    bool isMachine() const { return machine() != nullptr; }
    QString name() const;
    QString standing() const { return machine() ? desk()->standing(*machine()) : QString(); }
    int tone() const { return machine() ? int(desk()->tone(*machine())) : 0; }
    QVariantList warnings() const;
    QVariantList facts() const;
    QString fingerprint() const { return machine() ? JoinDesk::fingerprint(*machine()) : QString(); }
    bool canVouch() const { return machine() && desk()->canVouch(*machine()); }
    bool compares() const { return canVouch() && machine()->standing != JoinDesk::Machine::Standing::Fits; }
    QString whyNot() const { return m_chosen.isEmpty() ? QString() : why("operator"); }
    bool shutOut() const { return machine() && machine()->access != "open" && machine()->access != "copied"; }
    QString whyNotShut() const;
    QString whyNotAgain() const;

    QString askedName() const { return m_asked.isEmpty() ? QString() : desk()->nameOf(m_asked); }
    QString askedPrint() const;
    QString fingerprintLabel() const { return JoinDesk::fingerprintLabel(); }
    QString given() const { return m_given; }
    void setGiven(const QString &given);
    QString givenProblem() const;
    bool same() const;

    Q_INVOKABLE void newCode() { if (whyNotCode().isEmpty()) m_form.begin(); }
    Q_INVOKABLE void vouch();                                                     // at once for a key that joined with this person's code, else it asks
    Q_INVOKABLE void vouchAsked();
    Q_INVOKABLE void closeAsked();
    Q_INVOKABLE void vouchAll();
    Q_INVOKABLE void shut();                                                      // or let in again
    Q_INVOKABLE void again();
    Q_INVOKABLE void removeCode();
    Q_INVOKABLE void retry() { desk()->load(); }

signals:
    void changed();
    void vouchWanted();
    void vouchDone();

private:
    JoinDesk *desk() const { return m_core->joinDesk(); }
    QString why(const char *role) const;
    QString id() const { return m_chosen.section(u':', 1); }
    const JoinDesk::Machine *machine() const { return m_chosen.startsWith(u"machine:") ? desk()->find(id()) : nullptr; }
    QJsonObject code() const;                                                     // the chosen one, {} = none
    static QString codeName(const QJsonObject &code);
    int groupOf(const JoinDesk::Machine &m) const;
    QVariantMap rowOf(const JoinDesk::Machine &m) const;
    QVariantMap rowOf(const QJsonObject &code) const;
    void askServer();
    void refresh();
    ConsoleCore *m_core;
    JoinCodeForm m_form;
    RowsModel m_list;
    LiveTimer m_live;
    SureQuestion::Ask m_ask;
    QString m_chosen, m_search, m_asked, m_given;                                 // m_asked: the machine the open question is about
    bool m_any = false;                                                           // there is something, whatever the search hides
};

} // namespace updraft::fleet_ui
