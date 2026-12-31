// +--------------------------------------------------------------------------------------------------+
// | File:        ApprovalsDesk.h                                                                     |
// | Description: The work behind "Who may approve": what the fleet server has of the trust file and  |
// |              the requests that wait, and changes to it with the main key, which stays on this    |
// |              computer.                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/certs/RenewalRound.h"
#include "updraft/fleet_forms/Export.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/ui_style/Theme.h"

#include <QList>
#include <QObject>
#include <QString>

#include <functional>
#include <optional>
#include <string>

namespace updraft::fleet_ui
{

// The work behind "Who may approve": what the fleet server has of the trust file and the requests that wait, and
// changes to it with the main key, which stays on this computer. Nothing the server says is believed:
// certs::RenewalRound checks it against the root chosen here.
class UPDRAFT_FLEET_FORMS_EXPORT ApprovalsDesk : public QObject
{
    Q_OBJECT
public:
    using Round = certs::RenewalRound;
    using Edit =
        std::function<std::string(certs::TrustEditor& editor, const Round& round)>; // "" or why nothing is changed
    using Then = std::function<void(bool ok)>;

    explicit ApprovalsDesk(QtFleetClient* client, QObject* parent = nullptr);

    void load(Then then = {});
    void forget(); // signed out

    const std::optional<Round>& round() const { return m_round; }

    const std::optional<TrustFile>& file() const { return m_file; } // of that round; none = the fleet has none yet

    QList<certs::Renewal::State> states() const; // one for each request of the round
    int ready() const;                           // requests "Renew all" takes

    const QJsonObject& approver() const
    {
        return m_approver;
    } // GET /admin/approver; empty = this server approves nothing

    const QJsonObject& automation() const
    {
        return m_automation;
    } // GET /admin/automation; empty = no command is approved there

    QString problem() const { return m_problem; } // why there is nothing to show

    // Reads the round again, changes it and publishes the result; `done` is said when it worked.
    void change(const std::string& rootSecret, Edit edit, const QString& done, Then then = {});
    void renewAll(const std::string& rootSecret, Then then = {});
    void withdraw(const std::string& fingerprint);
    void replaceServer(const std::string& newId);     // a new key for the server, to be granted under a new name
    void replaceAutomation(const std::string& newId); // the same for the key that approves commands
    void stopAutomation();
    void resumeAutomation();
    void publishAnswer(const QByteArray& answer); // made where the root is: updraftctl cert renew --round
    static certs::Issuer::Validity validity(Account::Kind kind = Account::Kind::Person,
                                            bool shorter = false); // of a certificate made now
    // "" or why this can't be the key of the root chosen on this computer.
    static std::string rootProblem(const std::string& rootSecret);

signals:
    void changed();
    void trustTaken(); // this computer knows a newer trust file
    void said(const QString& text, updraft::ui_style::Tone tone);

private:
    static QString q(const std::string& s);

    void send(const QByteArray& method, const QString& path, const base::Json& body, const QString& done, Then then);
    void make(const std::string& rootSecret, const Edit& edit, const QString& done, Then then);
    void takeHere(const std::string& json, const std::string& signature,
                  const std::string& roots); // the trust file that was just published
    void fail(const QString& why, const Then& then);

    QtFleetClient* m_client;
    std::optional<Round> m_round;
    std::optional<TrustFile> m_file;
    QJsonObject m_approver;
    QJsonObject m_automation;
    QString m_problem;
};

} // namespace updraft::fleet_ui
