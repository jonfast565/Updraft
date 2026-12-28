#include "Tls.h"

#include "Clock.h"
#include "Secured.h"
#include "updraft/legacy/Files.h"

#include <cstring>
#include <ctime>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>

namespace updraft::legacy
{

// The old seed is replaced at once, so no two starts use the same one. It is an extra: everything needed is gathered
// anew.
void Tls::prepare()
{
    if (m_prepared)
    {
        return;
    }

    m_prepared = true;

    const std::string seed = m_host.paths().join(m_folder, "seed.bin");
    std::string ignored;

    if (const auto old = Files::read(m_host, seed, 64, &ignored))
    {
        m_random.add(*old);
    }

    if (gather)
    {
        gather(m_random);
    }

    if (clock && !m_random.ready())
    {
        m_random.stir(clock);
    }

    std::string next(32, '\0');
    if (m_random.fill(next.data(), next.size()))
    {
        Files::write(m_host, seed, next, &ignored);
    }
}

std::unique_ptr<Stream> Tls::over(std::unique_ptr<Stream> plain, const std::string& server, std::string* why)
{
    prepare();

    if (!m_random.ready())
    {
        *why = "this computer has no random numbers for https";

        return nullptr;
    }

    Clock::use(m_host);

    auto secured = std::make_unique<Secured>(std::move(plain), m_host, m_random);

    return secured->open(m_host.paths().join(m_folder, "roots.pem"), server, why) ? std::move(secured) : nullptr;
}

} // namespace updraft::legacy

extern "C" mbedtls_ms_time_t mbedtls_ms_time(void)
{
    return updraft::legacy::Clock::milliseconds();
}

extern "C" struct tm* mbedtls_platform_gmtime_r(const mbedtls_time_t* at, struct tm* out)
{
    using namespace std::chrono;
    const sys_seconds t{ seconds(*at) };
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
