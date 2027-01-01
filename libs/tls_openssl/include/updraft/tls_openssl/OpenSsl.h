// +--------------------------------------------------------------------------------------------------+
// | File:        OpenSsl.h                                                                           |
// | Description: TLS for the servers with OpenSSL 3: 1.2 and 1.3, no renegotiation, no compression.  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/tls_openssl/Export.h"

#include <string>

struct ssl_ctx_st;

namespace updraft::tls
{

// TLS for the servers with OpenSSL 3: 1.2 and 1.3, no renegotiation, no compression.
class UPDRAFT_TLS_OPENSSL_EXPORT OpenSsl
{
public:
    // From a PEM certificate chain and a PEM private key (RSA or EC); nullptr and *err when either is unusable. The
    // caller frees it (asio's ssl::context does).
    static ssl_ctx_st* serverContext(const std::string& certFile, const std::string& keyFile, std::string* err);
    // SHA-256 of the key (SubjectPublicKeyInfo) in the first certificate of a PEM file, 64 hex digits; "" = there is
    // none.
    static std::string keyHash(const std::string& certFile);
    enum class KeyType
    {
        Ec,
        Rsa
    }; // EC P-256, RSA 2048
    // A fresh key and a self-signed certificate for 127.0.0.1 / localhost, written as PEM files: for tests, and for a
    // server whose key its fleet vouches for, where nobody looks at the rest of the certificate.
    static bool writeSelfSigned(const std::string& certFile, const std::string& keyFile, std::string* err,
                                KeyType type = KeyType::Ec, int days = 30);

private:
    static bool readable(const std::string& path);
};

} // namespace updraft::tls
