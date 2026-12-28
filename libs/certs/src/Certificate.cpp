#include "updraft/certs/Certificate.h"

#include "Ossl.h"
#include "updraft/base/Crypto.h"

#include <memory>

namespace updraft::certs
{

using tls::Handles;

namespace
{

constexpr const char* kUsageBase = "2.25.164267968751687244820210641082084361560";

Handles::Cert decode(std::string_view der)
{
    const auto* p = reinterpret_cast<const unsigned char*>(der.data());
    Handles::Cert cert(d2i_X509(nullptr, &p, long(der.size())));

    ERR_clear_error();
    return cert && p == reinterpret_cast<const unsigned char*>(der.data()) + der.size()
               ? std::move(cert)
               : nullptr; // and nothing after it
}

std::string oidText(const ASN1_OBJECT* o)
{
    char text[128];
    const int n = OBJ_obj2txt(text, sizeof text, o, 1);

    return n > 0 && n < int(sizeof text) ? std::string(text, std::size_t(n)) : std::string();
}

// The one extended key usage, "" when there is none, nullopt when there are several.
std::optional<std::string> usage(X509* x)
{
    using Usages = std::unique_ptr<EXTENDED_KEY_USAGE, Handles::Deleter<EXTENDED_KEY_USAGE_free>>;
    const Usages all(static_cast<EXTENDED_KEY_USAGE*>(X509_get_ext_d2i(x, NID_ext_key_usage, nullptr, nullptr)));

    if (!all)
    {
        return std::string();
    }

    if (sk_ASN1_OBJECT_num(all.get()) != 1)
    {
        return std::nullopt;
    }

    return oidText(sk_ASN1_OBJECT_value(all.get(), 0));
}

std::optional<Certificate::Kind> kindOf(X509* x)
{
    const auto currentUsage = usage(x);

    if (!currentUsage)
    {
        return std::nullopt;
    }

    for (const auto k :
    {
        Certificate::Kind::Root, Certificate::Kind::Service, Certificate::Kind::Person, Certificate::Kind::Machine,
        Certificate::Kind::Automation
    })
    {
        if (*currentUsage == Certificate::usageOf(k))
        {
            return k;
        }
    }

    return std::nullopt;
}

// Whether what a certificate may issue fits its kind: a root anything, a fleet server machines and nothing below them,
// the others nothing.
bool issuingFits(X509* x, Certificate::Kind kind, bool ca)
{
    if (kind == Certificate::Kind::Root)
    {
        return ca;
    }

    if (!ca)
    {
        return true;
    }

    return kind == Certificate::Kind::Service && X509_get_pathlen(x) == 0;
}

} // namespace

Certificate::Kind Certificate::kindFor(Account::Kind account)
{
    switch (account)
    {
    case Account::Kind::Service:
        return Kind::Service;
    case Account::Kind::Person:
        return Kind::Person;
    case Account::Kind::Automation:
        break;
    }

    return Kind::Automation;
}

std::string Certificate::usageOf(Kind kind)
{
    return kind == Kind::Root ? std::string() : std::string(kUsageBase) + '.' + std::to_string(int(kind));
}

std::optional<Certificate> Certificate::parse(std::string_view der, std::string* why)
{
    const auto fail = [why](const char* text)
    {
        if (why)
        {
            *why = text;
        }

        return std::nullopt;
    };

    const Handles::Cert cert = der.empty() || der.size() > kMaxDer ? nullptr : decode(der);

    if (!cert)
    {
        return fail("it is not a certificate");
    }

    const std::uint32_t flags = X509_get_extension_flags(cert.get());

    if (flags & (EXFLAG_INVALID | EXFLAG_CRITICAL))
    {
        return fail("it has extensions this version does not know");
    }

    Certificate certificate;
    certificate.m_der = der;
    certificate.m_key = Ossl::rawPublicKey(X509_get0_pubkey(cert.get()));

    if (certificate.m_key.empty() || X509_get_signature_nid(cert.get()) != NID_ED25519)
    {
        return fail("it is not an Ed25519 certificate");
    }

    const auto name = Ossl::commonName(X509_get_subject_name(cert.get()));
    const auto from = Ossl::time(X509_get0_notBefore(cert.get()));
    const auto until = Ossl::time(X509_get0_notAfter(cert.get()));

    if (!name || !from || !until || *from >= *until)
    {
        return fail("its name or its dates are not valid");
    }

    const auto kind = kindOf(cert.get());

    certificate.m_ca = flags & EXFLAG_CA;

    if (!kind || !issuingFits(cert.get(), *kind, certificate.m_ca))
    {
        return fail("it is not one of Updraft's certificates");
    }

    certificate.m_name = *name;
    certificate.m_kind = *kind;
    certificate.m_from = *from;
    certificate.m_until = *until;
    return certificate;
}

std::optional<Certificate> Certificate::parsePem(std::string_view pem, std::string* why)
{
    const auto der = pem.size() <= kMaxPem ? Ossl::fromPem("CERTIFICATE", pem) : std::nullopt;
    if (der)
    {
        return parse(*der, why);
    }

    if (why)
    {
        *why = "it is not one certificate in PEM form";
    }

    return std::nullopt;
}

std::optional<Certificate> Certificate::parseRoot(std::string_view pem, std::string* why)
{
    return asRoot(parsePem(pem, why), why);
}

std::optional<Certificate> Certificate::parseRootText(std::string_view base64, std::string* why)
{
    const auto der = base::Crypto::fromBase64Up(base64, kMaxDer);

    return asRoot(parse(der.value_or(std::string()), why), why);
}

std::string Certificate::text() const
{
    return base::Crypto::toBase64(m_der);
}

std::optional<Certificate> Certificate::asRoot(std::optional<Certificate> c, std::string* why)
{
    if (!c)
    {
        return std::nullopt;
    }

    if (c->m_kind == Kind::Root && c->issuedBy(*c))
    {
        return c;
    }

    if (why)
    {
        *why = "it is not a root certificate";
    }

    return std::nullopt;
}

std::string Certificate::pem() const
{
    return Ossl::pem("CERTIFICATE", m_der);
}

bool Certificate::issuedBy(const Certificate& issuer) const
{
    const Handles::Cert cert = decode(m_der);
    const Handles::Cert by = decode(issuer.m_der);

    if (!cert || !by || !issuer.m_ca)
    {
        return false;
    }

    if (X509_NAME_cmp(X509_get_issuer_name(cert.get()), X509_get_subject_name(by.get())) != 0)
    {
        return false;
    }

    const bool good = X509_verify(cert.get(), X509_get0_pubkey(by.get())) == 1;

    ERR_clear_error();
    return good;
}

std::string Certificate::mismatch(const Certificate& root, const Account& a, const AccountCertificate& listed)
{
    std::string why;
    const auto parsed = parse(listed.x509, &why);

    if (!parsed)
    {
        return why;
    }

    if (!parsed->issuedBy(root))
    {
        return "it was not issued by the root itself";
    }

    if (parsed->m_name != a.id)
    {
        return "it is for '" + parsed->m_name + "'";
    }

    if (parsed->m_kind != kindFor(a.kind))
    {
        return "it is of another kind";
    }

    if (parsed->m_key != listed.key || parsed->m_from != listed.from || parsed->m_until != listed.until)
    {
        return "the trust file says something else about it";
    }

    return {};
}

Trust::CertificateCheck Certificate::checkedBy(const Certificate& root)
{
    return [root](const Account& a, const AccountCertificate& c)
    {
        return mismatch(root, a, c);
    };
}

Trust Certificate::trustIn(const Certificate& root)
{
    const auto under = [](std::string_view der)
    {
        const auto next = asRoot(parse(der, nullptr), nullptr);

        return next ? checkedBy(*next) : Trust::CertificateCheck();
    };

    return Trust(root.key(), checkedBy(root), under);
}

} // namespace updraft::certs
