#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <mbedtls/md.h>
#include <mbedtls/x509_crt.h>

namespace updraft::legacy {

// Reads DER, one value after the other. After anything unexpected it is at its end and `bad`.
class Der {
public:
    explicit Der(std::string_view bytes) : m_left(bytes) {}
    static constexpr int kInteger = 2, kOctets = 4, kOid = 6, kTime = 24, kSequence = 0x30, kSet = 0x31;
    static constexpr int tagged(int n, bool made = true) { return (made ? 0xA0 : 0x80) | n; }

    bool more() const { return !m_left.empty(); }
    bool bad() const { return m_bad; }
    bool at(int tag) const { return more() && static_cast<unsigned char>(m_left[0]) == tag; }
    std::string_view take(int tag);                    // what is in the next value, which must have this tag
    std::string_view any();                            // the same for whatever comes
    std::string_view whole(int tag);                   // with its tag and length
    Der in(int tag) { const auto inner = take(tag); Der d(inner); d.m_bad = m_bad; return d; }

private:
    std::string_view m_left;
    bool m_bad = false;
};

// Signed data (PKCS #7, CMS) with one signer, as inside a signed Windows program or a time stamp.
class Cms {
public:
    using Chain = std::vector<std::string_view>;       // certificates, the signer's first

    // `from`: what is in the outermost sequence; it outlives this. nullopt: not such data, or more than is understood.
    static std::optional<Cms> read(std::string_view from);
    // The signature is the signer's, and over this content. Says nothing of who that is.
    bool holds() const;

    std::string_view type() const { return m_type; }                  // an object identifier's bytes
    std::string_view content() const { return m_content; }
    std::string_view signature() const { return m_signature; }
    const Chain &chain() const { return m_chain; }
    std::vector<std::string_view> unsignedValues(std::string_view oid) const { return values(m_unsigned, oid); }

    static mbedtls_md_type_t strong(std::string_view algorithm);      // SHA-256 or better, else none
    static std::string hash(mbedtls_md_type_t with, std::string_view first, std::string_view second = {});

private:
    static std::vector<std::string_view> values(std::string_view attributes, std::string_view oid);
    bool readSigner(Der signer, const Chain &certificates);

    std::string_view m_type, m_content, m_digest, m_signed, m_signature, m_unsigned;   // m_signed: the attributes, without tag and length
    std::string m_signedHead;                                                         // the tag and length they are signed with
    Chain m_chain;
};

} // namespace updraft::legacy
