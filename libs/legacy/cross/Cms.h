// +--------------------------------------------------------------------------------------------------+
// | File:        Cms.h                                                                               |
// | Description: Signed data (PKCS #7, CMS) with one signer, as inside a signed Windows program or a |
// |              time stamp.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Der.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include <mbedtls/md.h>
#include <mbedtls/x509_crt.h>

namespace updraft::legacy
{

// Signed data (PKCS #7, CMS) with one signer, as inside a signed Windows program or a time stamp.
class Cms
{
public:
    using Chain = std::vector<std::string_view>; // certificates, the signer's first

    // `from`: what is in the outermost sequence; it outlives this. nullopt: not such data, or more than is understood.
    static std::optional<Cms> read(std::string_view from);
    // The signature is the signer's, and over this content. Says nothing of who that is.
    bool holds() const;

    std::string_view type() const { return m_type; } // an object identifier's bytes

    std::string_view content() const { return m_content; }

    std::string_view signature() const { return m_signature; }

    const Chain& chain() const { return m_chain; }

    std::vector<std::string_view> unsignedValues(std::string_view oid) const { return values(m_unsigned, oid); }

    static mbedtls_md_type_t strong(std::string_view algorithm); // SHA-256 or better, else none
    static std::string hash(mbedtls_md_type_t with, std::string_view first, std::string_view second = {});

private:
    static std::vector<std::string_view> values(std::string_view attributes, std::string_view oid);
    static void addValues(Der set, std::vector<std::string_view>* found);
    bool readSigner(Der signer, const Chain& certificates);

    // m_signed: the attributes, without tag and length
    std::string_view m_type;
    std::string_view m_content;
    std::string_view m_digest;
    std::string_view m_signed;
    std::string_view m_signature;
    std::string_view m_unsigned;
    std::string m_signedHead; // the tag and length they are signed with
    Chain m_chain;
};

} // namespace updraft::legacy
