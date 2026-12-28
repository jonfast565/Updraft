#include "Ossl.h"

#include "updraft/base/Crypto.h"

#include <openssl/pem.h>

#include <chrono>
#include <cstdio>
#include <ctime>

namespace updraft::certs
{

using base::Crypto;
using tls::Handles;

const unsigned char* Ossl::u(std::string_view s)
{
    return reinterpret_cast<const unsigned char*>(s.data());
}

// libsodium keeps the seed and then the public key; OpenSSL wants the seed alone.
Handles::Key Ossl::secretKey(std::string_view secret)
{
    if (secret.size() != Crypto::kSecretKeyBytes)
    {
        return nullptr;
    }

    Handles::Key key(EVP_PKEY_new_raw_private_key(EVP_PKEY_ED25519, nullptr, u(secret), 32));

    return key && rawPublicKey(key.get()) == secret.substr(32) ? std::move(key) : nullptr;
}

Handles::Key Ossl::publicKey(std::string_view raw)
{
    return Handles::Key(raw.size() == Crypto::kPublicKeyBytes
                            ? EVP_PKEY_new_raw_public_key(EVP_PKEY_ED25519, nullptr, u(raw), raw.size())
                            : nullptr);
}

std::string Ossl::rawPublicKey(const EVP_PKEY* key)
{
    std::string out(Crypto::kPublicKeyBytes, '\0');
    std::size_t n = out.size();

    if (!key || EVP_PKEY_get_base_id(key) != EVP_PKEY_ED25519)
    {
        return {};
    }

    return EVP_PKEY_get_raw_public_key(key, reinterpret_cast<unsigned char*>(out.data()), &n) == 1 && n == out.size()
               ? out
               : std::string();
}

bool Ossl::setName(X509_NAME* to, const std::string& commonName)
{
    if (commonName.empty() || commonName.size() > 64)
    {
        return false; // the limit of a common name
    }

    return X509_NAME_add_entry_by_NID(to, NID_commonName, MBSTRING_UTF8, u(commonName), int(commonName.size()), -1,
                                      0) == 1;
}

std::optional<std::string> Ossl::commonName(const X509_NAME* name)
{
    if (!name || X509_NAME_entry_count(name) != 1)
    {
        return std::nullopt;
    }

    const X509_NAME_ENTRY* result = X509_NAME_get_entry(name, 0);

    if (OBJ_obj2nid(X509_NAME_ENTRY_get_object(result)) != NID_commonName)
    {
        return std::nullopt;
    }

    unsigned char* text = nullptr;
    const int n = ASN1_STRING_to_UTF8(&text, X509_NAME_ENTRY_get_data(result));

    if (n < 0)
    {
        return std::nullopt;
    }

    std::string out(reinterpret_cast<char*>(text), std::size_t(n));

    OPENSSL_free(text);
    return out.empty() || out.find('\0') != std::string::npos ? std::nullopt : std::optional(std::move(out));
}

bool Ossl::setTime(ASN1_TIME* to, base::TimePoint t)
{
    std::string text; // 2026-12-23T12:00:00Z -> 20261223120000Z

    for (const char c : base::Time::toIso(t))
    {
        if (c != '-' && c != ':' && c != 'T')
        {
            text += c;
        }
    }

    return ASN1_TIME_set_string_X509(to, text.c_str()) == 1;
}

std::optional<base::TimePoint> Ossl::time(const ASN1_TIME* t)
{
    std::tm tm{};

    if (!t || ASN1_TIME_to_tm(t, &tm) != 1)
    {
        return std::nullopt;
    }

    char iso[40];

    std::snprintf(iso, sizeof iso, "%04d-%02d-%02dT%02d:%02d:%02dZ", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
                  tm.tm_hour, tm.tm_min, tm.tm_sec);
    return base::Time::parseIso(iso);
}

std::string Ossl::pem(const char* type, std::string_view der)
{
    Handles::Bio out(BIO_new(BIO_s_mem()));

    if (!out || PEM_write_bio(out.get(), type, "", u(der), long(der.size())) <= 0)
    {
        return {};
    }

    char* data = nullptr;
    const long n = BIO_get_mem_data(out.get(), &data);

    return std::string(data, std::size_t(n));
}

std::optional<std::string> Ossl::fromPem(const char* type, std::string_view pem)
{
    Handles::Bio in(BIO_new_mem_buf(pem.data(), int(pem.size())));
    std::optional<std::string> out;

    for (int blocks = 0; in; ++blocks)
    {
        char* name = nullptr;
        char* header = nullptr;
        unsigned char* data = nullptr;
        long n = 0;

        if (PEM_read_bio(in.get(), &name, &header, &data, &n) != 1)
        {
            break;
        }

        const bool good = blocks == 0 && std::string_view(name) == type && !*header;

        out = good ? std::optional(std::string(reinterpret_cast<char*>(data), std::size_t(n))) : std::nullopt;
        OPENSSL_free(name);
        OPENSSL_free(header);
        OPENSSL_free(data);

        if (!good)
        {
            break;
        }
    }

    ERR_clear_error();
    return out;
}

} // namespace updraft::certs
