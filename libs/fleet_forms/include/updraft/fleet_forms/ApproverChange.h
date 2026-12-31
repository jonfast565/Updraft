// +--------------------------------------------------------------------------------------------------+
// | File:        ApproverChange.h                                                                    |
// | Description: One change to who may approve, whichever window asks for it: what a person reads    |
// |              before the main key approves, and what is changed then.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/ApprovalMode.h"
#include "updraft/fleet_forms/ApprovalsDesk.h"
#include "updraft/fleet_forms/Export.h"

#include <QString>

#include <optional>

namespace updraft::fleet_ui
{

// One change to who may approve, whichever window asks for it: what a person reads before the main key approves, and
// what is changed then.
struct UPDRAFT_FLEET_FORMS_EXPORT ApproverChange
{
    QString title;
    QString summary;
    QString warning;
    QString verb;
    QString done;
    ApprovalsDesk::Edit edit; // none: ApprovalsDesk::renewAll()
    bool lossy = false;       // something that counts now counts no longer
    // For a new certificate of a person who runs code: how long it lasts is chosen where the main key is asked for.
    // It makes the edit then.
    std::function<ApprovalsDesk::Edit(bool shorter)> lasting;
    bool shorter = false; // what is suggested
    std::string
        // the fingerprint of a key nothing proves: approved only when it was typed as read out (certs::ReadOut)
        readOut;

    static ApproverChange renewAll(const ApprovalsDesk& desk);
    // `instead`: the account it takes the place of, "" = a new one. The request goes along by its fingerprint: only the
    // key a person was read out gets in.
    static ApproverChange grant(const certs::Renewal& request, const std::string& instead,
                                const certs::TrustEditor::Entry& who,
                                const Account* old = nullptr); // `old`: that account
    static ApproverChange automation(ApproverChange change, const QString& machines,
                                     const QString& doubt); // says what it means that nobody approves
    static ApproverChange
    renew(const certs::Renewal& request, const Account& account, certs::Renewal::State state,
          bool checked); // the next certificate of an account that is there; `checked`: the list is vouched for
    static ApproverChange rights(const Account& account, const std::vector<std::string>& may,
                                 const std::optional<std::vector<std::string>>&
                                     machines = {}); // none = they stay as they are when it is approved
    // Who does not hear of a revocation goes on trusting the key until its certificate ends: "" when it has.
    static QString atTheLatest(const Account& account, base::TimePoint now);
    static ApproverChange dropOld(const Account& account); // the older of its two certificates
    static ApproverChange revoke(const Account& account);
    static ApproverChange mode(fleet::ApprovalMode::Kind kind);

    // The words both windows use.
    static QString modeName(fleet::ApprovalMode::Kind kind);
    static QString kindName(Account::Kind kind);
    static int modeOf(const TrustFile& file); // -1: set one by one
    static QString waitsAs(certs::Renewal::State state);
    static QString stateOf(const Account& account,
                           base::TimePoint now); // "", "Ends in 12 days", "Ended", "Old and new both count"
    static QString automationText(const QJsonObject& automation); // GET /admin/automation
    static QString serverText(const QJsonObject& approver);
    static QString day(base::TimePoint when);
    static QString
    fingerprint(const std::string& whole); // all of it, in groups and on two lines: it is read out and compared
    // What an account of that kind can hold, and what is suggested for a new one: a service is most often a fleet
    // server.
    static std::vector<std::string> possible(Account::Kind kind);
    static std::vector<std::string> usual(Account::Kind kind);

    static QString q(const std::string& s);
    static ApproverChange grantWords(const QString& id, const QString& old,
                                     const certs::TrustEditor::Entry& who); // what grant() says
    static const certs::Renewal* find(const certs::RenewalRound& round, const std::string& fingerprint);
    static certs::Renewal::State standing(const certs::RenewalRound& round, const certs::Renewal& request,
                                          const TrustFile& file);
};

} // namespace updraft::fleet_ui
