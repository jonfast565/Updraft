// +--------------------------------------------------------------------------------------------------+
// | File:        Secured.h                                                                           |
// | Description: TLS over a plain connection with Mbed TLS, for the clients for old systems.         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Host.h"
#include "updraft/legacy/RandomPool.h"

#include <cstring>
#include <ctime>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>

namespace updraft::legacy
{

class Secured : public Stream
{
public:
    Secured(std::unique_ptr<Stream> plain, Host& host, RandomPool& random)
        : m_plain(std::move(plain)),
          m_host(host),
          m_random(random)
    {
        mbedtls_ssl_init(&m_ssl);
        mbedtls_ssl_config_init(&m_config);
        mbedtls_x509_crt_init(&m_roots);
    }

    ~Secured() override;

    Secured(const Secured&) = delete;
    Secured& operator=(const Secured&) = delete;

    bool open(const std::string& roots, const std::string& server, std::string* why);

    std::ptrdiff_t read(char* to, std::size_t max) override;

    bool write(const char* from, std::size_t count) override;

    Ready ready() override { return mbedtls_ssl_check_pending(&m_ssl) ? Ready::Yes : m_plain->ready(); }

    bool finish() override { return true; }

private:
    // numbers the library passes on as they are
    static constexpr int kBroken = -0x0050;
    static constexpr int kNoRandom = -0x0051;

    static int random(void* self, unsigned char* to, std::size_t n)
    {
        return static_cast<Secured*>(self)->m_random.fill(to, n) ? 0 : kNoRandom;
    }

    static int send(void* self, const unsigned char* from, std::size_t n)
    {
        return static_cast<Secured*>(self)->m_plain->write(reinterpret_cast<const char*>(from), n) ? int(n) : kBroken;
    }

    static int receive(void* self, unsigned char* to, std::size_t n)
    {
        Secured& secured = *static_cast<Secured*>(self);

        secured.m_host.working({});

        const std::ptrdiff_t got = secured.m_plain->read(reinterpret_cast<char*>(to), n);

        return got < 0 ? kBroken : int(got);
    }

    std::string reason(int e) const;

    std::unique_ptr<Stream> m_plain;
    Host& m_host;
    RandomPool& m_random;
    mbedtls_ssl_context m_ssl;
    mbedtls_ssl_config m_config;
    mbedtls_x509_crt m_roots;
    bool m_open = false;
};

} // namespace updraft::legacy
