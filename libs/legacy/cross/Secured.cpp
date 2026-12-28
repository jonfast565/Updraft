#include "Secured.h"

#include "updraft/legacy/Files.h"

#include <mbedtls/platform.h>
#include <mbedtls/platform_time.h>
#include <cstring>
#include <ctime>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>

namespace updraft::legacy
{

Secured::~Secured()
{
    if (m_open)
    {
        mbedtls_ssl_close_notify(&m_ssl);
    }

    mbedtls_ssl_free(&m_ssl);
    mbedtls_ssl_config_free(&m_config);
    mbedtls_x509_crt_free(&m_roots);
}

bool Secured::open(const std::string& roots, const std::string& server, std::string* why)
{
    constexpr std::size_t kMaxRoots = 2 << 20;
    std::string unread;
    const auto pem = Files::read(m_host, roots, kMaxRoots, &unread);

    // Certificates it does not know are left out; it is an error only when none is left.
    if (!pem ||
        (mbedtls_x509_crt_parse(&m_roots, reinterpret_cast<const unsigned char*>(pem->c_str()), pem->size() + 1),
         m_roots.version == 0))
    {
        *why = "https needs the list of authorities, " + roots;

        return false;
    }

    const bool set = mbedtls_ssl_config_defaults(&m_config, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM,
                                                 MBEDTLS_SSL_PRESET_DEFAULT) == 0;

    mbedtls_ssl_conf_authmode(&m_config, MBEDTLS_SSL_VERIFY_REQUIRED);
    mbedtls_ssl_conf_ca_chain(&m_config, &m_roots, nullptr);
    mbedtls_ssl_conf_rng(&m_config, &Secured::random, this);

    if (!set || mbedtls_ssl_setup(&m_ssl, &m_config) != 0 || mbedtls_ssl_set_hostname(&m_ssl, server.c_str()) != 0)
    {
        *why = "there is not enough memory for https";

        return false;
    }

    mbedtls_ssl_set_bio(&m_ssl, this, &Secured::send, &Secured::receive, nullptr);

    const int result = mbedtls_ssl_handshake(&m_ssl);

    m_open = result == 0;

    if (result != 0)
    {
        *why = reason(result);
    }

    return m_open;
}

std::ptrdiff_t Secured::read(char* to, std::size_t max)
{
    const int n = mbedtls_ssl_read(&m_ssl, reinterpret_cast<unsigned char*>(to), max);

    if (n >= 0)
    {
        return n;
    }

    return n == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY ? 0 : -1; // a connection that is only cut off is not an end
}

bool Secured::write(const char* from, std::size_t count)
{
    while (count > 0)
    {
        const int n = mbedtls_ssl_write(&m_ssl, reinterpret_cast<const unsigned char*>(from), count);

        if (n <= 0)
        {
            return false;
        }

        from += n;
        count -= std::size_t(n);
    }

    return true;
}

std::string Secured::reason(int e) const
{
    const std::uint32_t bad = mbedtls_ssl_get_verify_result(&m_ssl);
    if (e == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED)
    {
        if (bad & MBEDTLS_X509_BADCERT_CN_MISMATCH)
        {
            return "its certificate is for another server";
        }

        if (bad & (MBEDTLS_X509_BADCERT_EXPIRED | MBEDTLS_X509_BADCERT_FUTURE))
        {
            return "its certificate is not valid today. Check this computer's clock.";
        }

        return "this computer doesn't trust its certificate issuer";
    }

    if (e == kNoRandom)
    {
        return "this computer has no random numbers for https";
    }

    if (e == kBroken || e == MBEDTLS_ERR_SSL_CONN_EOF)
    {
        return "the connection broke off";
    }

    char code[16];

    std::snprintf(code, sizeof code, "-0x%04X", unsigned(-e));
    return std::string("it speaks no https this client knows (") + code + ")";
}

} // namespace updraft::legacy
