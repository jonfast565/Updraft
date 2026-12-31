// +--------------------------------------------------------------------------------------------------+
// | File:        CertificateKeeper.h                                                                 |
// | Description: Looks after certificates while the console runs: asks for this person's next one a  |
// |              month before theirs ends, warns before any ends, and renews by itself when a person |
// |              chose to keep the main key here.                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/ApprovalsDesk.h"
#include "updraft/fleet_ui/Export.h"
#include "updraft/ui_style/Notification.h"

#include <QList>
#include <QObject>
#include <QSet>
#include <QTimer>

#include <functional>

namespace updraft::fleet_ui
{

// Looks after certificates while the console runs: asks for this person's next one a month before theirs ends, warns
// before any ends, and renews by itself when a person chose to keep the main key here. Certificates last 90 days, so
// once an hour is often enough.
class UPDRAFT_FLEET_UI_EXPORT CertificateKeeper : public QObject
{
    Q_OBJECT
public:
    struct UPDRAFT_FLEET_UI_EXPORT Due
    {
        // "account:alex", "Alex from IT"; id also says what was told already
        QString id;
        QString what;
        base::TimePoint until{};
        enum class Kind
        {
            Account,
            Root,
            Policy,
            Expiry
        } kind = Kind::Account;

        bool ended(base::TimePoint now) const { return until <= now; }

        bool urgent(base::TimePoint now) const { return until <= now + AccountCertificate::kUrgent; }

        QString text(base::TimePoint now) const; // "The certificate of Alex ends in 6 days."
    };

    static constexpr std::chrono::hours kRootBefore{ 180 * 24 };

    CertificateKeeper(QtFleetClient* client, ApprovalsDesk* desk, QObject* parent = nullptr);

    void setAdmin(std::function<bool()> admin) { m_admin = std::move(admin); } // who is signed in may see the requests

    void setPolicy(std::function<std::string()> file)
    {
        m_policy = std::move(file);
    } // this computer's copy of the published policy, or ""

    void look(base::TimePoint now);

    const QList<Due>& due() const { return m_due; }

    // What ends within a month, the soonest first. `policy`, `signature`: the published policy, "" when it is not
    // known.
    static QList<Due> find(const Trust& trust, base::TimePoint rootUntil, const std::string& policy,
                           const std::string& signature, base::TimePoint now);

signals:
    void looked(); // before anything is renewed with a root that is kept here
    void dueChanged();
    void asked(); // the server has a new request of this person
    void notificationRaised(const updraft::notify::Notification& n);
    void problem(const QString& why);

private:
    static QString q(const std::string& s);

    static std::optional<Due> expiry(const std::string& policy,
                                     base::TimePoint now); // by the date in the policy itself
    // The certificate of `key`, if it ends later than `last`.
    static std::optional<Due> later(std::optional<Due> last, const Account& account, const std::string& key);
    static QList<Due> policyDue(const TrustFile& file, const std::string& policy, const std::string& signature,
                                base::TimePoint now);
    void askForMine(base::TimePoint now);
    void leave(const std::string& fingerprint, const std::string& request);
    void renewWithSavedRoot();
    void tell(base::TimePoint now);

    QtFleetClient* m_client;
    ApprovalsDesk* m_desk;
    std::function<bool()> m_admin;
    std::function<std::string()> m_policy;
    QList<Due> m_due;
    QSet<QString> m_told; // once each: a month before, and a week before
    std::string m_left;   // the request the server has
    bool m_renewing = false;
    QTimer m_timer;
};

} // namespace updraft::fleet_ui
