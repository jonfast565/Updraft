#include "Tls.h"

#include "updraft/lite/Files.h"

#include <chrono>
#include <cstring>
#include <ctime>

#include <mbedtls/platform.h>
#include <mbedtls/platform_time.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>

namespace updraft::lite {

namespace {

// Certificates are good for a time. These clients run one thing after the other, so one clock at a time is enough.
class Clock {
public:
    static void use(Host &host) { s_host = &host; mbedtls_platform_set_time(&Clock::now); }
    static mbedtls_time_t now(mbedtls_time_t *out)
    {
        const auto t = mbedtls_time_t(std::chrono::duration_cast<std::chrono::seconds>(s_host->now().time_since_epoch()).count());
        if (out) *out = t;
        return t;
    }
    static std::int64_t milliseconds() { return s_host ? s_host->uptimeSeconds() * 1000 : 0; }

private:
    static inline Host *s_host = nullptr;
};

class Secured : public Stream {
public:
    Secured(std::unique_ptr<Stream> plain, Host &host, RandomPool &random) : m_plain(std::move(plain)), m_host(host), m_random(random)
    {
        mbedtls_ssl_init(&m_ssl);
        mbedtls_ssl_config_init(&m_config);
        mbedtls_x509_crt_init(&m_roots);
    }
    ~Secured() override
    {
        if (m_open) mbedtls_ssl_close_notify(&m_ssl);
        mbedtls_ssl_free(&m_ssl);
        mbedtls_ssl_config_free(&m_config);
        mbedtls_x509_crt_free(&m_roots);
    }
    Secured(const Secured &) = delete;
    Secured &operator=(const Secured &) = delete;

    bool open(const std::string &roots, const std::string &server, std::string *why)
    {
        constexpr std::size_t kMaxRoots = 2 << 20;
        std::string unread;
        const auto pem = Files::read(m_host, roots, kMaxRoots, &unread);
        // Certificates it does not know are left out; it is an error only when none is left.
        if (!pem || (mbedtls_x509_crt_parse(&m_roots, reinterpret_cast<const unsigned char *>(pem->c_str()), pem->size() + 1), m_roots.version == 0)) {
            *why = "https needs the list of authorities, " + roots;
            return false;
        }
        const bool set = mbedtls_ssl_config_defaults(&m_config, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT) == 0;
        mbedtls_ssl_conf_authmode(&m_config, MBEDTLS_SSL_VERIFY_REQUIRED);
        mbedtls_ssl_conf_ca_chain(&m_config, &m_roots, nullptr);
        mbedtls_ssl_conf_rng(&m_config, &Secured::random, this);
        if (!set || mbedtls_ssl_setup(&m_ssl, &m_config) != 0 || mbedtls_ssl_set_hostname(&m_ssl, server.c_str()) != 0) { *why = "there is not enough memory for https"; return false; }
        mbedtls_ssl_set_bio(&m_ssl, this, &Secured::send, &Secured::receive, nullptr);
        const int e = mbedtls_ssl_handshake(&m_ssl);
        m_open = e == 0;
        if (e != 0) *why = reason(e);
        return m_open;
    }

    std::ptrdiff_t read(char *to, std::size_t max) override
    {
        const int n = mbedtls_ssl_read(&m_ssl, reinterpret_cast<unsigned char *>(to), max);
        if (n >= 0) return n;
        return n == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY ? 0 : -1;   // a connection that is only cut off is not an end
    }
    bool write(const char *from, std::size_t count) override
    {
        while (count > 0) {
            const int n = mbedtls_ssl_write(&m_ssl, reinterpret_cast<const unsigned char *>(from), count);
            if (n <= 0) return false;
            from += n;
            count -= std::size_t(n);
        }
        return true;
    }
    bool finish() override { return true; }

private:
    static constexpr int kBroken = -0x0050, kNoRandom = -0x0051;   // numbers the library passes on as they are

    static int random(void *self, unsigned char *to, std::size_t n) { return static_cast<Secured *>(self)->m_random.fill(to, n) ? 0 : kNoRandom; }
    static int send(void *self, const unsigned char *from, std::size_t n) { return static_cast<Secured *>(self)->m_plain->write(reinterpret_cast<const char *>(from), n) ? int(n) : kBroken; }
    static int receive(void *self, unsigned char *to, std::size_t n)
    {
        Secured &s = *static_cast<Secured *>(self);
        s.m_host.working({});
        const std::ptrdiff_t got = s.m_plain->read(reinterpret_cast<char *>(to), n);
        return got < 0 ? kBroken : int(got);
    }

    std::string reason(int e) const
    {
        const std::uint32_t bad = mbedtls_ssl_get_verify_result(&m_ssl);
        if (e == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED) {
            if (bad & MBEDTLS_X509_BADCERT_CN_MISMATCH) return "its certificate is for another server";
            if (bad & (MBEDTLS_X509_BADCERT_EXPIRED | MBEDTLS_X509_BADCERT_FUTURE)) return "its certificate is not good today. Is this computer's clock right?";
            return "its certificate is from nobody this computer trusts";
        }
        if (e == kNoRandom) return "this computer has no random numbers for https";
        if (e == kBroken || e == MBEDTLS_ERR_SSL_CONN_EOF) return "the connection broke off";
        char code[16];
        std::snprintf(code, sizeof code, "-0x%04X", unsigned(-e));
        return std::string("it speaks no https this client knows (") + code + ")";
    }

    std::unique_ptr<Stream> m_plain;
    Host &m_host;
    RandomPool &m_random;
    mbedtls_ssl_context m_ssl;
    mbedtls_ssl_config m_config;
    mbedtls_x509_crt m_roots;
    bool m_open = false;
};

} // namespace

// The old seed is replaced at once, so no two starts use the same one. It is an extra: everything needed is gathered anew.
void Tls::prepare()
{
    if (m_prepared) return;
    m_prepared = true;
    const std::string seed = m_host.paths().join(m_folder, "seed.bin");
    std::string ignored;
    if (const auto old = Files::read(m_host, seed, 64, &ignored)) m_random.add(*old);
    if (gather) gather(m_random);
    if (clock && !m_random.ready()) m_random.stir(clock);
    std::string next(32, '\0');
    if (m_random.fill(next.data(), next.size())) Files::write(m_host, seed, next, &ignored);
}

std::unique_ptr<Stream> Tls::over(std::unique_ptr<Stream> plain, const std::string &server, std::string *why)
{
    prepare();
    if (!m_random.ready()) { *why = "this computer has no random numbers for https"; return nullptr; }
    Clock::use(m_host);
    auto s = std::make_unique<Secured>(std::move(plain), m_host, m_random);
    return s->open(m_host.paths().join(m_folder, "roots.pem"), server, why) ? std::move(s) : nullptr;
}

} // namespace updraft::lite

extern "C" mbedtls_ms_time_t mbedtls_ms_time(void) { return updraft::lite::Clock::milliseconds(); }

extern "C" struct tm *mbedtls_platform_gmtime_r(const mbedtls_time_t *at, struct tm *out)
{
    using namespace std::chrono;
    const sys_seconds t{seconds(*at)};
    const auto day = floor<days>(t);
    const year_month_day date(day);
    const hh_mm_ss clock(t - day);
    *out = {};
    out->tm_year = int(date.year()) - 1900;
    out->tm_mon = int(unsigned(date.month())) - 1;
    out->tm_mday = int(unsigned(date.day()));
    out->tm_hour = int(clock.hours().count());
    out->tm_min = int(clock.minutes().count());
    out->tm_sec = int(clock.seconds().count());
    return out;
}
