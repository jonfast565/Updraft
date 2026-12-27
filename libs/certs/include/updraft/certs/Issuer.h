// +--------------------------------------------------------------------------------------------------+
// | File:        Issuer.h                                                                            |
// | Description: Issues certificates with a root's private key (64 bytes, as everywhere in Updraft). |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Secret.h"
#include "updraft/certs/Certificate.h"
#include "updraft/certs/Request.h"
#include "updraft/model/RootChain.h"

namespace updraft::certs
{

// Issues certificates with a root's private key (64 bytes, as everywhere in Updraft). It is held only as long as this
// object.
class UPDRAFT_CERTS_EXPORT Issuer
{
public:
    ~Issuer() { base::Secret::wipe(m_secret); }

    Issuer(const Issuer&) = default;
    Issuer(Issuer&&) = default;
    Issuer& operator=(const Issuer&) = default;
    Issuer& operator=(Issuer&&) = default;

    struct Validity
    {
        base::TimePoint from;
        base::TimePoint until;
    };

    // `server`: a service that may issue the certificates of machines, which is a fleet server.
    struct Wanted
    {
        Certificate::Kind kind = Certificate::Kind::Person;
        Validity validity;
        bool server = false;
    };

    static std::optional<Certificate> makeRoot(const std::string& fleetName, std::string_view secretKey, Validity v,
                                               std::string* why);
    // nullopt (and *why) when the key is not that certificate's.
    static std::optional<Issuer> with(Certificate certificate, std::string secretKey, std::string* why);
    std::optional<Certificate> issue(const Request& request, const Wanted& wanted, std::string* why) const;
    // For a machine, by a fleet server; not beyond the issuer's own end.
    std::optional<Certificate> issueMachine(const std::string& machine, const std::string& key, Validity v,
                                            std::string* why) const;
    // The same certificate from this root: name, key, purpose and dates stay. For an account that a root before this
    // one vouched for.
    std::optional<Certificate> reissue(const Certificate& before, std::string* why) const;
    // From this root to the next, at the end of the chain; "" also when that step is there already.
    std::string handOver(const Issuer& next, RootChain* chain) const;

    const Certificate& certificate() const { return m_certificate; }

    std::string approveTrust(std::string_view json) const; // the .sig file of a trust file; "" unless this is a root

private:
    std::optional<Certificate> certify(const std::string& name, const std::string& key, const Wanted& wanted,
                                       std::string* why) const;

    Issuer(Certificate c, std::string secret)
        : m_certificate(std::move(c)),
          m_secret(std::move(secret))
    {}

    Certificate m_certificate;
    std::string m_secret;
};

} // namespace updraft::certs
