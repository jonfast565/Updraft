// +--------------------------------------------------------------------------------------------------+
// | File:        Ossl.h                                                                              |
// | Description: The few OpenSSL calls the certificates need, with Updraft's own types on the        |
// |              outside.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Handles.h"
#include "updraft/base/Time.h"

#include <optional>
#include <string>
#include <string_view>

namespace updraft::certs
{

// The few OpenSSL calls the certificates need, with Updraft's own types on the outside.
class Ossl
{
public:
    static tls::Handles::Key secretKey(std::string_view secret); // from 64 bytes; null when they are not a key pair
    static tls::Handles::Key publicKey(std::string_view raw);
    static std::string rawPublicKey(const EVP_PKEY* key); // "" unless it is Ed25519
    static bool setName(X509_NAME* to, const std::string& commonName);
    static std::optional<std::string> commonName(const X509_NAME* name); // the only entry of the name, else nullopt
    static bool setTime(ASN1_TIME* to, base::TimePoint t);
    static std::optional<base::TimePoint> time(const ASN1_TIME* t);
    static std::string pem(const char* type, std::string_view der);
    static std::optional<std::string> fromPem(const char* type,
                                              std::string_view pem); // exactly one block, of this type

private:
    static const unsigned char* u(std::string_view s);
};

} // namespace updraft::certs
