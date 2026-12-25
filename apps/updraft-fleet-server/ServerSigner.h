#pragma once
#include "AuditLog.h"
#include "FleetTrust.h"
#include "updraft/accounts/RateLimiter.h"
#include "updraft/certs/Issuer.h"
#include "updraft/base/Json.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/model/MachineSettings.h"
#include "updraft/publish/PolicyPublisher.h"

#include <memory>
#include <optional>
#include <string>
#include <vector>

// The fleet server's own account: a service account with a key made here, which never leaves. It signs everyday work for admins who are
// signed in with an account of their own (accounts::Access::Signing), and only what it has put together itself: nobody can hand it a document.
//
//   GET  /admin/signer                        -> {"signer": null | {account, fingerprint, until?, may, problem, next?}}
//   POST /admin/signer {"replace": "<new id>"}  the key was stolen: a new one, to be granted under a new id in place of the old account
//   POST /admin/policy {"base", "changes"}    base: the SHA-256 of the policy they were made for, "" when there is none
//                                             -> {"serial", "file", "signature", "warnings"}
//   POST /admin/catalog {"base", "changes"}   the same for catalog.json. What is let in there was signed by a person (updraft::Grant).
//
// Everything is worked out from the keys here and the published files, so it can be stopped at any point. Used under the server's lock.
class ServerSigner {
public:
    using Json = updraft::base::Json;
    using TimePoint = updraft::base::TimePoint;
    struct Options {
        std::string account;   // what to ask for the first time; later the trust file says whose key this is
        std::string keys;      // a folder only this server's account can read
        bool on() const { return !account.empty() || !keys.empty(); }
        // "" when these go together with the rest: never a folder that is handed out.
        static std::string problem(const Options &o, const std::string &updates, const std::string &rootFile);
    };
    struct Answer { int status; Json body; };

    ServerSigner(FleetTrust &trust, AuditLog &audit, updraft::accounts::RateLimiter::Clock clock = {}) : m_trust(trust), m_audit(audit), m_limits(std::move(clock)) {}
    bool start(const Options &o, const std::string &updates, TimePoint now, std::string *err);
    bool on() const { return m_ring != nullptr; }

    // Takes the next step that is due: a request before the certificate ends, the new key once it is listed, the policy and the catalogue signed again with it.
    void tick(TimePoint now);
    // What to compare before granting a key without a proof: said here, on the server itself, because what a console shows came over the network.
    static std::string toCompare(const std::string &request);
    std::string waiting() const;   // the request (certs::Renewal) of the key that waits for its certificate, "" = none does
    Json state(TimePoint now) const;
    Answer replace(const std::string &newId, TimePoint now);
    // Certificates of machines, which say whose key it is and give no right. nullopt while this server has no certificate itself.
    std::optional<updraft::certs::Certificate> certifyMachine(const std::string &machine, const std::string &key, updraft::certs::Issuer::Validity v, TimePoint now) const;
    std::optional<TimePoint> machinesUntil(TimePoint now) const;                 // how long one can last
    bool issued(const updraft::certs::Certificate &c, TimePoint now) const;      // with the certificate this server has now
    // For systems without TLS, which seal what they send for this server's key: its key now, "" without a certificate; and what it shares with a
    // machine's key, "" when `mine` is not one of its own.
    std::string presentKey(TimePoint now) const;
    std::string agree(const std::string &mine, const std::string &theirs) const;
    Answer changePolicy(const Json &body, const std::string &who, TimePoint now);
    Answer changeCatalog(const Json &body, const std::string &who, TimePoint now);
    // Settings for one machine, which SettingsDesk put together. nullopt when that needs a person's key instead.
    std::optional<std::string> signSettings(const updraft::SettingsFile &f, TimePoint now) const;
    std::string settingsProblem(updraft::SettingsSchema::Part part, const std::string &machine, TimePoint now) const;   // "" = this server may

private:
    struct Names { std::string askedAs, account, next; };   // the option's value, the id the active key is asked for, and the next one's
    Names names() const;
    bool keep(const Names &n) const;
    std::optional<updraft::certs::Certificate> own(TimePoint now) const;
    const updraft::Account *listed(const std::string &publicKey) const;
    bool prepare(const std::string &id, std::string *why);
    struct Paper;
    Answer change(const Paper &paper, const Json &body, const std::string &who, TimePoint now);
    void signAgain(const Paper &paper, TimePoint now);
    updraft::publish::PolicyPublisher folder() const;
    Answer refuse(int status, const std::string &why, TimePoint now);

    FleetTrust &m_trust;
    AuditLog &m_audit;
    updraft::accounts::RateLimiter m_limits;
    std::string m_folder, m_updates, m_problem;
    std::unique_ptr<updraft::keys::KeyRing> m_ring;   // null = this server signs nothing
};
