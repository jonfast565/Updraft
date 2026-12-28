#include "updraft/certs/Request.h"

#include "Ossl.h"

#include <memory>

namespace updraft::certs
{

using tls::Handles;

namespace
{

using Req = std::unique_ptr<X509_REQ, Handles::Deleter<X509_REQ_free>>;

}

std::string Request::make(const std::string& name, std::string_view secretKey)
{
    const Handles::Key key = Ossl::secretKey(secretKey);
    const Req req(X509_REQ_new());

    if (!key || !req || !Ossl::setName(X509_REQ_get_subject_name(req.get()), name))
    {
        return {};
    }

    // Ed25519 hashes by itself: no digest is named
    if (X509_REQ_set_pubkey(req.get(), key.get()) != 1 || X509_REQ_sign(req.get(), key.get(), nullptr) <= 0)
    {
        return {};
    }

    unsigned char* der = nullptr;
    const int n = i2d_X509_REQ(req.get(), &der);

    if (n <= 0)
    {
        return {};
    }

    const std::string out =
        Ossl::pem("CERTIFICATE REQUEST", std::string_view(reinterpret_cast<char*>(der), std::size_t(n)));

    OPENSSL_free(der);
    return out;
}

std::optional<Request> Request::parse(std::string_view pem, std::string* why)
{
    const auto fail = [why](const char* text)
    {
        ERR_clear_error();

        if (why)
        {
            *why = text;
        }

        return std::nullopt;
    };

    const auto der = pem.size() <= 16 * 1024 ? Ossl::fromPem("CERTIFICATE REQUEST", pem) : std::nullopt;
    const auto* p = der ? reinterpret_cast<const unsigned char*>(der->data()) : nullptr;
    const Req req(der ? d2i_X509_REQ(nullptr, &p, long(der->size())) : nullptr);

    if (!req)
    {
        return fail("it is not a certificate request");
    }

    EVP_PKEY* key = X509_REQ_get0_pubkey(req.get());
    Request out;
    out.m_key = Ossl::rawPublicKey(key);
    const auto name = Ossl::commonName(X509_REQ_get_subject_name(req.get()));

    if (out.m_key.empty() || !name)
    {
        return fail("it is not a request for one of Updraft's certificates");
    }

    if (X509_REQ_verify(req.get(), key) != 1)
    {
        return fail("whoever made the request does not hold its private key");
    }

    out.m_name = *name;
    return out;
}

} // namespace updraft::certs
