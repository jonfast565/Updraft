// +--------------------------------------------------------------------------------------------------+
// | File:        MachineIdentity.h                                                                   |
// | Description: This machine's own key, which signs everything it sends to its fleet server, and    |
// |              the certificate it got for it.                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/Export.h"
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/model/DocumentKind.h"
#include "updraft/model/EnrollCode.h"
#include "updraft/model/MachineKey.h"
#include "updraft/model/MachineProof.h"
#include "updraft/model/SealedLetter.h"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>

namespace updraft::agent
{

// This machine's own key, which signs everything it sends to its fleet server, and the certificate it got for it. Kept
// in machine.json in the state folder, which only the agent's account can read. The key is made here and never leaves.
//
// A key that is asked for is saved before it is sent: when the answer gets lost, the same one is asked for again.
class UPDRAFT_AGENT_CONFIG_EXPORT MachineIdentity
{
public:
    static constexpr const char* kFile = "/machine.json";
    static constexpr const char* kCodeFile = "/enroll.code";

    explicit MachineIdentity(std::string stateDir)
        : m_dir(std::move(stateDir))
    {}

    ~MachineIdentity() { wipe(); }

    MachineIdentity(const MachineIdentity&) = default;
    MachineIdentity& operator=(const MachineIdentity&) = default;
    bool load(std::string* why); // also again, when another process may have written it; false when it is damaged

    bool joined() const { return !m_key.empty(); }

    // The key is for the machine it was made on. False, and it is not used, when this one has another id: it has to
    // join by itself.
    bool belongsTo(const std::string& machine);

    const std::string& certificate() const { return m_certificate; } // DER, "" = none yet

    std::string key() const { return m_key.empty() ? std::string() : m_key.substr(32); } // the public half

    base::TimePoint made() const { return m_made; }

    // The Authorization header of one request; "" while it has not joined. Each is good once.
    std::string authorization(const std::string& method, const std::string& url, const std::string& body);

    void goOnFrom(std::int64_t counter)
    {
        m_counter = std::max(m_counter, counter - 1);
    } // this machine's clock went back

    // What this machine vouches for with its key, 64 raw bytes; "" while it has not joined.
    std::string sign(DocumentKind kind, std::string_view text) const;
    // What was sealed to this machine, also when that was a moment before its key was renewed.
    SealedLetter::Opened open(std::string_view about, std::string_view letter) const;

    // Joining: what to send to /v1/enroll, and what to do with the answer.
    std::optional<base::Json> join(const EnrollCode& code, const std::string& machine, std::string* why);
    bool accepted(const base::Json& answer, const std::string& machine, std::string* why);
    // Renewing: what to send to /v1/renew once the key is old enough, and what to do with the answer.
    std::optional<base::Json> renewal(base::TimePoint now, std::string* why);
    bool renewed(const base::Json& answer, std::string* why);
    bool keepCertificate(const std::string& base64, std::string* why);

private:
    static std::string secretOf(const base::Json& v);
    static bool fail(std::string* why, const std::string& text);

    bool save(std::string* why) const;
    void wipe(); // overwrites the keys

    std::string m_dir;
    std::string m_machine;
    std::string m_realm;
    std::string m_key;
    std::string m_next;
    std::string m_before;
    std::string m_certificate;
    std::string m_run;
    base::TimePoint m_made{};
    std::int64_t m_counter = 0;
};

} // namespace updraft::agent
