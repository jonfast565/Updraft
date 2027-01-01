// +--------------------------------------------------------------------------------------------------+
// | File:        OwnKey.h                                                                            |
// | Description: A key of this server's own, made here and never leaving its folder: the request for |
// |              its certificate, the next key once that ends, and a new one after a theft.          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "AuditLog.h"
#include "FleetTrust.h"
#include "updraft/base/Json.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/keys/SavedKey.h"

#include <memory>
#include <optional>
#include <string>
#include <vector>

// A key of this server's own, made here and never leaving its folder: the request for its certificate, the next key
// once that ends, and a new one after a theft. Which account it belongs to, and what that may do, is the trust file's
// word. Everything is worked out from the keys here, so it can be stopped at any point. Used under the server's lock.
class OwnKey
{
public:
    using Json = updraft::base::Json;
    using TimePoint = updraft::base::TimePoint;

    struct Options
    {
        std::string account; // what to ask for the first time; later the trust file says whose key this is
        std::string keys;    // a folder only this server's account can read

        bool on() const { return !account.empty() || !keys.empty(); }
    };

    struct Events
    {
        const char* renewed;
        const char* replaced;
    }; // for the record

    struct Answer
    {
        int status;
        Json body;
    };

    OwnKey(FleetTrust& trust, AuditLog& audit, Events events)
        : m_trust(trust),
          m_audit(audit),
          m_events(events)
    {}

    // "" when neither folder lies in the other. Links are followed: what counts is where the keys would really lie.
    static bool apart(const std::string& folder, const std::string& other);
    bool start(const Options& o, TimePoint now, std::string* err);

    bool on() const { return m_ring != nullptr; }

    // Takes the next step that is due: the new key once it is listed, a request before the certificate ends.
    void tick(TimePoint now);
    // What to compare before granting a key without a proof: said here, on the server itself, because what a console
    // shows came over the network.
    static std::string toCompare(const std::string& request);
    std::string
    waiting() const; // the request (certs::Renewal) of the key that waits for its certificate, "" = none does
    Json state(const std::string& problem) const; // problem: what else is wrong, "" = nothing
    Answer replace(const std::string& newId, TimePoint now);

    std::optional<updraft::keys::SavedKey> active() const { return on() ? m_ring->approver() : std::nullopt; }

    std::vector<updraft::keys::SavedKey> all() const { return m_ring->all(); }

    const updraft::Account* account() const; // of the active key, null = the trust file lists it nowhere

    std::string name() const; // that account's, or the one it asks a certificate for

    updraft::keys::KeyRing::Loaded secret() const { return m_ring->approvalKey(); }

    std::vector<std::string> openingKeys() const { return m_ring->openingKeys(); }

private:
    struct Names
    {
        std::string askedAs;
        std::string account;
        std::string next;
    }; // the option's value, the id the active key is asked for, and the next one's

    static std::string newKey();

    Names names() const;
    bool keep(const Names& n) const;
    const updraft::Account* listed(const std::string& publicKey) const;
    bool prepare(const std::string& id, std::string* why);

    FleetTrust& m_trust;
    AuditLog& m_audit;
    Events m_events;
    std::string m_folder;
    std::string m_problem;
    std::unique_ptr<updraft::keys::KeyRing> m_ring; // null = off
};
