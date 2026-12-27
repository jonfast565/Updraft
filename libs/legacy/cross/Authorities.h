// +--------------------------------------------------------------------------------------------------+
// | File:        Authorities.h                                                                       |
// | Description: Whether a chain of certificates leads to an authority this computer trusts.         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Cms.h"
#include "updraft/legacy/Host.h"

#include <optional>
#include <string>
#include <vector>

#include <mbedtls/x509_crl.h>
#include <mbedtls/x509_crt.h>

namespace updraft::legacy
{

// Whether a chain of certificates leads to an authority this computer trusts.
class Authorities
{
public:
    Authorities(Host& host, const std::string& folder); // roots.pem, and signers.pem when it is there
    ~Authorities();
    Authorities(const Authorities&) = delete;
    Authorities& operator=(const Authorities&) = delete;

    bool any() const { return m_roots.version != 0; }

    // `purpose`: an extended key usage the first one must have. `when`: the certificates must be good then, not now.
    // `revocation`: ask each authority for its list. "" or what is wrong.
    std::string problem(const Cms::Chain& chain, std::string_view purpose, const mbedtls_x509_time& when,
                        bool revocation);

private:
    struct Pass;

    static const unsigned char* bytes(std::string_view s);

    bool load(const std::string& file);
    std::string fetch(const mbedtls_x509_crt& of); // its authority's list into m_revoked
    static std::vector<std::string> lists(const mbedtls_x509_crt& of);
    static void addAddresses(Der point, std::vector<std::string>* found);
    static int each(void* pass, mbedtls_x509_crt* one, int depth, std::uint32_t* flags);

    Host& m_host;
    mbedtls_x509_crt m_roots;
    mbedtls_x509_crl m_revoked;
};

} // namespace updraft::legacy
