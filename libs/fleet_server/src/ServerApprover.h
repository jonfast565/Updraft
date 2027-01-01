// +--------------------------------------------------------------------------------------------------+
// | File:        ServerApprover.h                                                                    |
// | Description: The fleet server's own account: a service account with a key made here, which never |
// |              leaves.                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "OwnKey.h"
#include "updraft/accounts/RateLimiter.h"
#include "updraft/base/Json.h"
#include "updraft/certs/Issuer.h"
#include "updraft/discover/Answer.h"
#include "updraft/discover/Question.h"
#include "updraft/model/SettingsFile.h"
#include "updraft/model/VouchedServer.h"
#include "updraft/publish/PolicyPublisher.h"

#include <optional>
#include <string>
#include <vector>

// The fleet server's own account: a service account with a key made here, which never leaves. It approves everyday work
// for admins who are signed in with an account of their own (accounts::Access::Approving), and only what it has put
// together itself: nobody can hand it a document.
//
//   GET  /admin/approver                        -> {"approver": null | {account, fingerprint, until?, may, problem,
//   next?}} POST /admin/approver {"replace": "<new id>"}  the key was stolen: a new one, to be granted under a new id
//   in place of the old account POST /admin/policy {"base", "changes"}    base: the SHA-256 of the policy they were
//   made for, "" when there is none
//                                             -> {"serial", "file", "signature", "warnings"}
//   POST /admin/catalog {"base", "changes"}   the same for catalog.json. What is let in there was approved by a person
//   (updraft::Grant).
//
// Everything is worked out from the keys here and the published files, so it can be stopped at any point. Used under
// the server's lock.
class ServerApprover
{
public:
    using Json = updraft::base::Json;
    using TimePoint = updraft::base::TimePoint;
    using Options = OwnKey::Options;
    using Answer = OwnKey::Answer;
    // "" when these go together with the rest: never a folder that is handed out.
    static std::string problem(const Options& o, const std::string& updates, const std::string& rootFile);

    ServerApprover(FleetTrust& trust, AuditLog& audit, updraft::accounts::RateLimiter::Clock clock = {})
        : m_trust(trust),
          m_audit(audit),
          m_key(trust, audit, { "signer-renewed", "signer-replaced" }),
          m_limits(std::move(clock))
    {}

    bool start(const Options& o, const std::string& updates, TimePoint now, std::string* err);

    bool on() const { return m_key.on(); }

    // Takes the next step that is due: a request before the certificate ends, the new key once it is listed, the policy
    // and the catalogue approved again with it.
    void tick(TimePoint now);

    std::string waiting() const { return m_key.waiting(); }

    Json state(TimePoint now) const;
    Answer replace(const std::string& newId, TimePoint now);
    // Certificates of machines, which say whose key it is and give no right. nullopt while this server has no
    // certificate itself.
    std::optional<updraft::certs::Certificate> certifyMachine(const std::string& machine, const std::string& key,
                                                              updraft::certs::Issuer::Validity v, TimePoint now) const;
    std::optional<TimePoint> machinesUntil(TimePoint now) const;            // how long one can last
    bool issued(const updraft::certs::Certificate& c, TimePoint now) const; // with the certificate this server has now
    // For systems without TLS, which seal what they send for this server's key: who it is, with its key now, whether or
    // not that has a certificate (they look for themselves, and a join code can vouch for it); and what it shares with
    // a machine's key, "" when `mine` is not one of its own.
    updraft::VouchedServer present() const;
    std::optional<TimePoint> until() const; // the end of its certificate; nullopt while it has none
    std::string agree(const std::string& mine, const std::string& theirs) const;
    // Where this server is, for whoever looks for it nearby: the one thing it signs that nobody asked for with an
    // account, and nothing but an address to try. Whoever asked checks whether this server counts.
    std::string sayWhere(const updraft::discover::Question& question, const updraft::discover::Answer::About& about,
                         const std::string& codeHash) const;
    Answer changePolicy(const Json& body, const std::string& who, TimePoint now);
    Answer changeCatalog(const Json& body, const std::string& who, TimePoint now);
    // Settings for one machine, which SettingsDesk put together. nullopt when that needs a person's key instead.
    std::optional<std::string> approveSettings(const updraft::SettingsFile& f, TimePoint now) const;
    std::string settingsProblem(updraft::SettingsSchema::Part part, const std::string& machine,
                                TimePoint now) const; // "" = this server may

private:
    std::optional<updraft::certs::Certificate> own(TimePoint now) const;
    struct Paper;
    Answer change(const Paper& paper, const Json& body, const std::string& who, TimePoint now);
    // Why these changes can't be made to the file that is there, "" = they can.
    static std::string baseProblem(const Paper& paper, const updraft::publish::PolicyFile& there, const Json& body,
                                   const updraft::Trust& trust, TimePoint now);
    void approveAgain(const Paper& paper, TimePoint now);
    updraft::publish::PolicyPublisher folder() const;
    Answer refuse(int status, const std::string& why, TimePoint now);

    FleetTrust& m_trust;
    AuditLog& m_audit;
    OwnKey m_key; // off = this server approves nothing
    updraft::accounts::RateLimiter m_limits;
    std::string m_updates;
    std::string m_problem;
};
