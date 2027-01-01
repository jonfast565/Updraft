#include "PinnedKey.h"

#include "updraft/base/Crypto.h"

#include <openssl/x509.h>
#include <openssl/x509_vfy.h>

namespace updraft::ws
{

// OpenSSL asks for each certificate of the chain and once more for each thing it finds wrong: what counts is always
// the server's own, whatever the question.
bool PinnedKey::operator()(bool, boost::asio::ssl::verify_context& context) const
{
    X509* server = X509_STORE_CTX_get0_cert(context.native_handle());

    if (!server)
    {
        return false;
    }

    unsigned char* der = nullptr;
    const int size = i2d_X509_PUBKEY(X509_get_X509_PUBKEY(server), &der);
    const std::string key =
        size > 0 ? std::string(reinterpret_cast<const char*>(der), std::size_t(size)) : std::string();

    OPENSSL_free(der);
    return !key.empty() && base::Crypto::sha256Hex(key) == m_sha256;
}

} // namespace updraft::ws
