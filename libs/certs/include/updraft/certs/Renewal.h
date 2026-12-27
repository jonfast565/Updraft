// +--------------------------------------------------------------------------------------------------+
// | File:        Renewal.h                                                                           |
// | Description: A request for an account's next certificate, signed with the key the account has    |
// |              now.                                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/certs/Export.h"
#include "updraft/certs/Request.h"
#include "updraft/model/AccountCertificate.h"
#include "updraft/model/Signature.h"
#include "updraft/model/TrustFile.h"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::certs
{

// A request for an account's next certificate, signed with the key the account has now. That proof lets many be granted
// at once: whoever carries it, a fleet server for one, can't put a key of its own into somebody's name.
class UPDRAFT_CERTS_EXPORT Renewal
{
public:
    static constexpr std::size_t kMaxBytes = 16 * 1024;
    // `presentSecret`: "" for a new account, or a key that is lost: then there is no proof. "" when a key is not whole.
    static std::string make(const std::string& id, std::string_view newSecret, std::string_view presentSecret);
    // Also reads a bare request in PEM form, which has no proof.
    static std::optional<Renewal> parse(std::string_view text, std::string* why);

    const Request& request() const { return m_request; }

    const std::string& account() const { return m_request.name(); }

    std::string fingerprint() const; // of the new key

    bool hasProof() const { return !m_signatures.empty(); }

    // The key of `account`, as listed, that signed it; nullptr when none did. One that has ended will do, one that was
    // dropped will not.
    const AccountCertificate* provenBy(const TrustFile& file) const;

    // What may be done with a request, seen beside the others that wait.
    // Rival: another key is asked for in the same name, which may be a thief. Alone: proven, but of automation, which
    // nobody renews along with the others.
    enum class State
    {
        Ready,
        Granted,
        NewAccount,
        NoProof,
        Rival,
        Alone
    };
    static std::vector<State> states(const std::vector<Renewal>& waiting, const TrustFile& file); // one for each

private:
    explicit Renewal(Request r)
        : m_request(std::move(r))
    {}

    Request m_request;
    std::string m_pem;
    std::vector<Signature> m_signatures;
};

} // namespace updraft::certs
