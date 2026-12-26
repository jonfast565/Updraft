#pragma once
#include "updraft/fleet/SigningMode.h"
#include "updraft/fleet_ui/SigningDesk.h"

#include <optional>

namespace updraft::fleet_ui {

// One change to who may sign, whichever window asks for it: what a person reads before the root's key signs, and what is changed then.
struct UPDRAFT_FLEET_UI_EXPORT SignerChange {
    QString title, summary, warning, verb, done;
    SigningDesk::Edit edit;          // none: SigningDesk::renewAll()
    bool lossy = false;              // something that counts now counts no longer
    // For a new certificate of a person who runs code: how long it lasts is chosen where the root's key is asked for. It makes the edit then.
    std::function<SigningDesk::Edit(bool shorter)> lasting;
    bool shorter = false;            // what is suggested

    static SignerChange renewAll(const SigningDesk &desk);
    // `instead`: the account it takes the place of, "" = a new one. The request goes along by its fingerprint: only the key a person compared gets in.
    static SignerChange grant(const certs::Renewal &request, const std::string &instead, const certs::TrustEditor::Entry &who, const Account *old = nullptr);   // `old`: that account
    static SignerChange automation(SignerChange change, const QString &machines, const QString &doubt);   // says what it means that nobody signs
    static SignerChange renew(const certs::Renewal &request, const Account &account, bool proven);      // the next certificate of an account that is there
    static SignerChange rights(const Account &account, const std::vector<std::string> &may, const std::optional<std::vector<std::string>> &machines = {});   // none = they stay as they are when it is signed
    // Who does not hear of a revocation goes on trusting the key until its certificate ends: "" when it has.
    static QString atTheLatest(const Account &account, base::TimePoint now);
    static SignerChange dropOld(const Account &account);                        // the older of its two certificates
    static SignerChange revoke(const Account &account);
    static SignerChange mode(fleet::SigningMode::Kind kind);

    // The words both windows use.
    static QString modeName(fleet::SigningMode::Kind kind);
    static QString kindName(Account::Kind kind);
    static int modeOf(const TrustFile &file);                                   // -1: set one by one
    static QString waitsAs(certs::Renewal::State state);
    static QString stateOf(const Account &account, base::TimePoint now);        // "", "Ends in 12 days", "Ended", "Old and new both count"
    static QString automationText(const QJsonObject &automation);          // GET /admin/automation
    static QString serverText(const QJsonObject &signer);
    static QString day(base::TimePoint when);
    static QString fingerprint(const std::string &whole);                       // all of it, in groups and on two lines: it is read out and compared
    // What an account of that kind can hold, and what is suggested for a new one: a service is most often a fleet server.
    static std::vector<std::string> possible(Account::Kind kind);
    static std::vector<std::string> usual(Account::Kind kind);
};

} // namespace updraft::fleet_ui
