#include "updraft/certs/Issuer.h"

#include "Ossl.h"
#include "Subject.h"
#include "updraft/base/Crypto.h"
#include "updraft/model/Signatures.h"

#include <algorithm>

namespace updraft::certs
{

using tls::Handles;
using Kind = Certificate::Kind;

namespace
{

bool add(X509* x, X509V3_CTX* ctx, int nid, const std::string& value)
{
    const Handles::Ext ext(X509V3_EXT_conf_nid(nullptr, ctx, nid, value.c_str()));

    return ext && X509_add_ext(x, ext.get(), -1) == 1;
}

bool addSerial(X509* x)
{
    std::string raw = base::Crypto::randomBytes(16);
    raw[0] = char(raw[0] & 0x7F); // positive, and so 16 bytes at most
    using Number = std::unique_ptr<BIGNUM, Handles::Deleter<BN_free>>;
    const Number number(BN_bin2bn(reinterpret_cast<const unsigned char*>(raw.data()), int(raw.size()), nullptr));

    return number && BN_to_ASN1_INTEGER(number.get(), X509_get_serialNumber(x));
}

bool addExtensions(X509* x, X509* issuer, Kind kind, bool ca)
{
    X509V3_CTX ctx;

    X509V3_set_ctx_nodb(&ctx);
    X509V3_set_ctx(&ctx, issuer, x, nullptr, nullptr, 0);

    const char* issues = kind == Kind::Root ? "critical,CA:TRUE"
                         : ca               ? "critical,CA:TRUE,pathlen:0"
                                            : "critical,CA:FALSE";

    return add(x, &ctx, NID_basic_constraints, issues) &&
           add(x, &ctx, NID_key_usage, ca ? "critical,digitalSignature,keyCertSign" : "critical,digitalSignature") &&
           add(x, &ctx, NID_subject_key_identifier, "hash") &&
           (kind == Kind::Root || add(x, &ctx, NID_authority_key_identifier, "keyid")) &&
           (kind == Kind::Root || add(x, &ctx, NID_ext_key_usage, Certificate::usageOf(kind)));
}

// `issuer`: null for a root, which signs itself.
std::optional<Certificate> make(const Subject& s, X509* issuer, EVP_PKEY* signer, std::string* why)
{
    const auto fail = [why](std::string text)
    {
        if (why)
        {
            *why = std::move(text);
        }

        return std::nullopt;
    };

    const Handles::Cert cert(X509_new());
    const Handles::Key key = Ossl::publicKey(s.key);

    if (!cert || !key || !signer)
    {
        return fail("the key is not an Ed25519 key");
    }

    if (s.validity.from >= s.validity.until)
    {
        return fail("it would end before it starts");
    }

    if (!Ossl::setName(X509_get_subject_name(cert.get()), s.name))
    {
        return fail("the name must have 1 to 64 characters");
    }

    X509_set_version(cert.get(), 2);

    const bool made = addSerial(cert.get()) && Ossl::setTime(X509_getm_notBefore(cert.get()), s.validity.from) &&
                      Ossl::setTime(X509_getm_notAfter(cert.get()), s.validity.until) &&
                      X509_set_pubkey(cert.get(), key.get()) == 1 &&
                      X509_set_issuer_name(cert.get(), X509_get_subject_name(issuer ? issuer : cert.get())) == 1 &&
                      addExtensions(cert.get(), issuer ? issuer : cert.get(), s.kind, s.ca) &&
                      X509_sign(cert.get(), signer, nullptr) > 0; // Ed25519 names no digest
    if (!made)
    {
        return fail(Handles::lastError("the certificate could not be made"));
    }

    unsigned char* der = nullptr;
    const int n = i2d_X509(cert.get(), &der);

    if (n <= 0)
    {
        return fail("the certificate could not be made");
    }

    const std::string bytes(reinterpret_cast<char*>(der), std::size_t(n));

    OPENSSL_free(der);
    return Certificate::parse(bytes, why); // what is handed out reads back
}

}

std::optional<Certificate> Issuer::makeRoot(const std::string& fleetName, std::string_view secretKey, Validity v,
                                            std::string* why)
{
    const Handles::Key key = Ossl::secretKey(secretKey);

    return make({ fleetName, Ossl::rawPublicKey(key.get()), Kind::Root, true, v }, nullptr, key.get(), why);
}

std::optional<Issuer> Issuer::with(Certificate certificate, std::string secretKey, std::string* why)
{
    const Handles::Key key = Ossl::secretKey(secretKey);
    if (key && certificate.canIssue() && Ossl::rawPublicKey(key.get()) == certificate.key())
    {
        return Issuer(std::move(certificate), std::move(secretKey));
    }

    if (why)
    {
        *why = "the private key does not belong to a certificate that can issue others";
    }

    return std::nullopt;
}

std::optional<Certificate> Issuer::issue(const Request& request, const Wanted& w, std::string* why) const
{
    const bool byRoot = m_certificate.kind() == Kind::Root;
    if (w.kind == Kind::Root || byRoot == (w.kind == Kind::Machine))
    {
        // a root issues accounts, a fleet server issues machines
        if (why)
        {
            *why = "this certificate can't issue one of that kind";
        }

        return std::nullopt;
    }

    return certify(request.name(), request.key(), w, why);
}

std::optional<Certificate> Issuer::issueMachine(const std::string& machine, const std::string& key, Validity v,
                                                std::string* why) const
{
    v.until = std::min(v.until, m_certificate.until());

    if (m_certificate.kind() == Kind::Service && v.from < v.until)
    {
        return certify(machine, key, { Kind::Machine, v }, why);
    }

    if (why)
    {
        *why = "only a fleet server's certificate, while it lasts, issues those of machines";
    }

    return std::nullopt;
}

std::optional<Certificate> Issuer::certify(const std::string& name, const std::string& key, const Wanted& w,
                                           std::string* why) const
{
    const auto* p = reinterpret_cast<const unsigned char*>(m_certificate.der().data());
    const Handles::Cert issuer(d2i_X509(nullptr, &p, long(m_certificate.der().size())));

    return make({ name, key, w.kind, w.server && w.kind == Kind::Service, w.validity }, issuer.get(),
                Ossl::secretKey(m_secret).get(), why);
}

std::optional<Certificate> Issuer::reissue(const Certificate& before, std::string* why) const
{
    if (m_certificate.kind() == Kind::Root && before.kind() != Kind::Root && before.kind() != Kind::Machine)
    {
        return certify(before.name(), before.key(),
                       { before.kind(), { before.from(), before.until() }, before.canIssue() }, why);
    }

    if (why)
    {
        *why = "only a root takes over the accounts of another";
    }

    return std::nullopt;
}

std::string Issuer::handOver(const Issuer& next, RootChain* chain) const
{
    if (m_certificate.kind() != Kind::Root || next.m_certificate.kind() != Kind::Root)
    {
        return "both have to be root certificates";
    }

    const auto& steps = chain->steps();

    if (!steps.empty() && steps.back().certificate == next.m_certificate.der() &&
        steps.back().approvedBy(m_certificate.key()))
    {
        return {};
    }

    if (!steps.empty() && steps.back().key != m_certificate.key())
    {
        return "roots.json leads to another root than this one";
    }

    return chain->add(m_secret, next.m_certificate.der(), next.m_secret);
}

std::string Issuer::approveTrust(std::string_view json) const
{
    return m_certificate.kind() == Kind::Root ? Signatures::file(DocumentKind::Trust, json, m_secret) : std::string();
}

} // namespace updraft::certs
