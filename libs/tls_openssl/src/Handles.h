// +--------------------------------------------------------------------------------------------------+
// | File:        Handles.h                                                                           |
// | Description: Owning handles for the OpenSSL objects the adapter makes: freed with the right      |
// |              call, never by hand.                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <openssl/bio.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>

#include <memory>
#include <string>

namespace updraft::tls
{

// Owning handles for the OpenSSL objects the adapter makes: freed with the right call, never by hand.
class Handles
{
public:
    template <auto Free>
    struct Deleter
    {
        template <class T>
        void operator()(T* p) const
        {
            Free(p);
        }
    };

    using Ctx = std::unique_ptr<SSL_CTX, Deleter<SSL_CTX_free>>;
    using Ssl = std::unique_ptr<SSL, Deleter<SSL_free>>;
    using Key = std::unique_ptr<EVP_PKEY, Deleter<EVP_PKEY_free>>;
    using Cert = std::unique_ptr<X509, Deleter<X509_free>>;
    using Bio = std::unique_ptr<BIO, Deleter<BIO_free_all>>;
    using Ext = std::unique_ptr<X509_EXTENSION, Deleter<X509_EXTENSION_free>>;

    // The oldest queued OpenSSL error as text (the queue is then cleared), or `fallback`.
    static std::string lastError(const char* fallback)
    {
        const unsigned long result = ERR_get_error();

        ERR_clear_error();

        if (!result)
        {
            return fallback;
        }

        char buf[256];

        ERR_error_string_n(result, buf, sizeof buf);
        return buf;
    }
};

} // namespace updraft::tls
