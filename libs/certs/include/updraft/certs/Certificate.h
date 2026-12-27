// +--------------------------------------------------------------------------------------------------+
// | File:        Certificate.h                                                                       |
// | Description: One X.509 certificate with an Ed25519 key, as Updraft makes them.                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/certs/Export.h"
#include "updraft/model/Trust.h"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::certs
{

// One X.509 certificate with an Ed25519 key, as Updraft makes them. What it is good for is in the trust file, not in
// here.
class UPDRAFT_CERTS_EXPORT Certificate
{
public:
    enum class Kind
    {
        Root,
        Service,
        Person,
        Machine,
        Automation
    }; // the number is part of usageOf: a new one goes to the end
    static Kind kindFor(Account::Kind account);
    static constexpr std::size_t kMaxDer = 4096;
    static constexpr std::size_t kMaxPem = 16 * 1024;
    // The extended key usage of a kind; "" for the root. The base is made from a random UUID (ITU-T X.667).
    static std::string usageOf(Kind kind);

    static std::optional<Certificate> parse(std::string_view der, std::string* why);
    static std::optional<Certificate> parsePem(std::string_view pem, std::string* why);
    static std::optional<Certificate> parseRoot(std::string_view pem,
                                                std::string* why); // and it is a root that signed itself
    // The same from a config file's root_certificate: what stands between the BEGIN and END lines of the PEM file, on
    // one line.
    static std::optional<Certificate> parseRootText(std::string_view base64, std::string* why);
    std::string text() const; // for that setting

    const std::string& der() const { return m_der; }

    std::string pem() const;

    const std::string& name() const { return m_name; } // the subject's common name: an account's or a machine's id

    const std::string& key() const { return m_key; } // 32 raw bytes

    Kind kind() const { return m_kind; }

    bool canIssue() const { return m_ca; }

    base::TimePoint from() const { return m_from; }

    base::TimePoint until() const { return m_until; }

    // Directly, with that very key. Dates are not looked at.
    bool issuedBy(const Certificate& issuer) const;

    AccountCertificate forTrustFile() const { return { m_key, m_from, m_until, m_der }; }

    // For model::Trust: each certificate in a trust file was issued by this root itself, for that account, kind, key
    // and time.
    static Trust::CertificateCheck checkedBy(const Certificate& root);
    // Trust in this root and in those that follow it; nothing is known under it yet.
    static Trust trustIn(const Certificate& root);

private:
    Certificate() = default;
    static std::optional<Certificate> asRoot(std::optional<Certificate> c, std::string* why);
    static std::string mismatch(const Certificate& root, const Account& a, const AccountCertificate& listed);

    std::string m_der;
    std::string m_name;
    std::string m_key;
    Kind m_kind = Kind::Root;
    bool m_ca = false;
    base::TimePoint m_from{};
    base::TimePoint m_until{};
};

} // namespace updraft::certs
