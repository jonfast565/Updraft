#pragma once
#include "updraft/tls_openssl/Export.h"
#include "updraft/tls/Tls.h"

#include <memory>
#include <string>

namespace updraft::tls {

// The OpenSSL 3 adapter: TLS 1.2 and 1.3, no renegotiation, no compression. The only code that includes OpenSSL.
class UPDRAFT_TLS_OPENSSL_EXPORT OpenSsl {
public:
    // A PEM certificate chain and a PEM private key (RSA or EC); nullptr and *err when either is unusable.
    static std::unique_ptr<ServerContext> server(const std::string &certFile, const std::string &keyFile, std::string *err);
    enum class KeyType { Ec, Rsa };   // EC P-256, RSA 2048
    // Tests: a fresh key and a self-signed certificate for 127.0.0.1 / localhost, written as PEM files.
    static bool writeSelfSigned(const std::string &certFile, const std::string &keyFile, std::string *err, KeyType type = KeyType::Ec);
};

} // namespace updraft::tls
