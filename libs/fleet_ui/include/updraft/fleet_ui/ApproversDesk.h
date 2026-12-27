// +--------------------------------------------------------------------------------------------------+
// | File:        ApproversDesk.h                                                                     |
// | Description: Who may approve: the people and services of the trust file, the requests that wait, |
// |              and how much needs a person.                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/TrustReach.h"
#include "updraft/fleet_ui/ConsoleCore.h"
#include "updraft/fleet_ui/RightsForm.h"
#include "updraft/fleet_ui/RootKeyForm.h"

namespace updraft::fleet_ui
{

// Who may approve: the people and services of the trust file, the requests that wait, and how much needs a person.
// Every change is a new trust file, so each one asks for the root's key. The server only passes all this on: what this
// computer could not check itself is shown as such.
class UPDRAFT_FLEET_UI_EXPORT ApproversDesk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by AccountsDesk")
    Q_PROPERTY(updraft::quick_style::RowsModel* list READ list CONSTANT FINAL) // group, text, line, tone
    Q_PROPERTY(QString chosen READ chosen WRITE setChosen NOTIFY changed FINAL)
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY changed FINAL)
    Q_PROPERTY(int state READ state NOTIFY changed FINAL)
    Q_PROPERTY(QString problem READ problem NOTIFY changed FINAL)
    Q_PROPERTY(QString doubt READ doubt NOTIFY changed FINAL)   // "" = the root chosen here approved what is shown
    Q_PROPERTY(QString whyNot READ whyNot NOTIFY changed FINAL) // nothing can be changed here
    Q_PROPERTY(int renewals READ renewals NOTIFY changed FINAL) // proven ones that wait
    Q_PROPERTY(QString renewText READ renewText NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNotRenew READ whyNotRenew NOTIFY changed FINAL)
    // what is chosen
    Q_PROPERTY(int kind READ kind NOTIFY changed FINAL)
    Q_PROPERTY(QString name READ name NOTIFY changed FINAL)
    Q_PROPERTY(QString about READ about NOTIFY changed FINAL)
    Q_PROPERTY(int aboutTone READ aboutTone NOTIFY changed FINAL)
    Q_PROPERTY(QString advice READ advice NOTIFY changed FINAL) // what to be careful about before a yes
    Q_PROPERTY(updraft::quick_style::RowsModel* facts READ facts CONSTANT FINAL) // name, value
    Q_PROPERTY(updraft::quick_style::RowsModel* late READ late CONSTANT
                   FINAL) // machines without the newest trust file: name, line
    Q_PROPERTY(QString moreLate READ moreLate NOTIFY changed FINAL)
    Q_PROPERTY(QString grantText READ grantText NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNotGrant READ whyNotGrant NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNotDrop READ whyNotDrop NOTIFY changed FINAL)
    // the fleet as a whole
    Q_PROPERTY(QStringList modes READ modes CONSTANT FINAL)
    Q_PROPERTY(int mode READ mode WRITE setMode NOTIFY changed FINAL) // -1: the rights were set one by one
    Q_PROPERTY(QString whyNotMode READ whyNotMode NOTIFY changed FINAL)
    Q_PROPERTY(QString serverText READ serverText NOTIFY changed FINAL)
    Q_PROPERTY(QString serverKey READ serverKey NOTIFY changed FINAL)        // its fingerprint
    Q_PROPERTY(bool serverApproves READ serverApproves NOTIFY changed FINAL) // it has a key that could be replaced
    Q_PROPERTY(QString automationText READ automationText NOTIFY changed FINAL)
    Q_PROPERTY(QString automationKey READ automationKey NOTIFY changed FINAL)
    Q_PROPERTY(bool automates READ automates NOTIFY changed FINAL) // this server has a key for commands
    Q_PROPERTY(bool automationStopped READ automationStopped NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNotResume READ whyNotResume NOTIFY changed FINAL)
    Q_PROPERTY(QString newNameTitle READ newNameTitle NOTIFY changed FINAL) // whose key the new name is for
    Q_PROPERTY(QString newName READ newName WRITE setNewName NOTIFY changed FINAL)
    Q_PROPERTY(QString newNameProblem READ newNameProblem NOTIFY changed FINAL)
    Q_PROPERTY(updraft::fleet_ui::RightsForm* rights READ rights CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::RootKeyForm* root READ root CONSTANT FINAL)
public:
    enum State
    {
        Shown,
        Loading,
        NoMatch,
        Failed
    };
    Q_ENUM(State)

    enum Kind
    {
        Fleet,
        Request,
        Approver,
        Reach
    }; // Reach: who has the trust file
    Q_ENUM(Kind)
    using Pick = std::function<QString(bool save)>; // a file for what goes to the root's computer and comes back
    explicit ApproversDesk(ConsoleCore* core, QObject* parent = nullptr);

    void setPick(Pick pick) { m_pick = std::move(pick); }

    ApprovalsDesk* work() { return &m_work; }

    void load() { m_work.load(); }

    void empty(); // signed out

    RowsModel* list() { return &m_list; }

    QString chosen() const { return m_chosen; }

    void setChosen(const QString& key);

    QString search() const { return m_search; }

    void setSearch(const QString& s);
    int state() const;

    QString problem() const { return m_work.problem(); }

    QString doubt() const { return m_doubt; }

    QString whyNot() const;

    int renewals() const { return m_work.ready(); }

    QString renewText() const;
    QString whyNotRenew() const;
    int kind() const;

    RowsModel* late() { return &m_late; }

    QString moreLate() const;
    QString name() const;
    QString about() const;
    int aboutTone() const;
    QString advice() const;

    RowsModel* facts() { return &m_facts; }

    QString grantText() const;
    QString whyNotGrant() const;
    QString whyNotDrop() const;
    static QStringList modes();

    int mode() const { return m_mode.value_or(present()); }

    void setMode(int at);
    QString whyNotMode() const;

    QString serverText() const { return ApproverChange::serverText(m_work.approver()); }

    QString serverKey() const;

    bool serverApproves() const { return !m_work.approver().isEmpty(); }

    QString automationText() const { return ApproverChange::automationText(m_work.automation()); }

    QString automationKey() const;

    bool automates() const { return !m_work.automation().isEmpty(); }

    bool automationStopped() const { return m_work.automation().contains(u"stopped"); }

    QString whyNotResume() const;

    QString newNameTitle() const
    {
        return m_forAutomation ? tr("Replace automation's key") : tr("Replace this server's key");
    }

    QString newName() const { return m_newName; }

    void setNewName(const QString& n)
    {
        m_newName = n;
        emit changed();
    }

    QString newNameProblem() const;

    RightsForm* rights() { return &m_rights; }

    RootKeyForm* root() { return &m_root; }

    Q_INVOKABLE void retry() { load(); }

    Q_INVOKABLE void renewAll();
    Q_INVOKABLE void grant(); // or renew: what the request is for
    Q_INVOKABLE void turnDown();
    Q_INVOKABLE void changeRights();
    Q_INVOKABLE void dropOld();
    Q_INVOKABLE void revoke();
    Q_INVOKABLE void changeMode();
    Q_INVOKABLE void askNewName();
    Q_INVOKABLE void askNewAutomationName();
    Q_INVOKABLE void replaceServer(); // or automation: whose name was asked for

    Q_INVOKABLE void stopAutomation() { m_work.stopAutomation(); } // at once: it loses nothing

    Q_INVOKABLE void resumeAutomation()
    {
        if (whyNotResume().isEmpty())
        {
            m_work.resumeAutomation();
        }
    }

    Q_INVOKABLE void saveRequests(); // for a root on another computer
    Q_INVOKABLE void openAnswer();

    Q_INVOKABLE void openMachine(const QString& id) { emit machineWanted(id); }

signals:
    void changed();
    void newNameAsked();
    void machineWanted(const QString& id);

private:
    static QString q(const std::string& s);

    QString listedKey(const QJsonObject& account) const;
    void show();
    void look();                                // for what is chosen
    bool isFound(const QVariantMap& row) const; // by the search
    QList<QVariantMap> fleetRows() const;
    QList<QVariantMap> requestRows() const;
    QList<QVariantMap> approverRows(Account::Kind kind) const;
    static QVariantMap approverRow(const Account& account);
    std::optional<certs::Renewal> chosenRequest() const;
    std::optional<Account> chosenAccount() const;
    void check();

    int present() const { return m_work.file() ? ApproverChange::modeOf(*m_work.file()) : -1; }

    void ask(ApproverChange change);
    void put(const QList<QPair<QString, QString>>& facts);
    void putRequest();
    void measure();
    void putReach();
    void putApprover();
    certs::Renewal::State requestState() const;
    static bool proven(certs::Renewal::State s);
    QString waitsAs(certs::Renewal::State s) const;
    ConsoleCore* m_core;
    ApprovalsDesk m_work;
    void offerMachines();
    RightsForm m_rights;
    RootKeyForm m_root;
    RowsModel m_list;
    RowsModel m_facts;
    RowsModel m_late;
    fleet::TrustReach m_reach;
    Pick m_pick;
    QString m_chosen;
    QString m_search;
    QString m_doubt;
    QString m_newName;
    bool m_forAutomation = false; // the new name
    std::optional<certs::Renewal> m_request;
    std::optional<Account> m_account;
    std::optional<int> m_mode; // picked, and not approved yet
};

} // namespace updraft::fleet_ui
