// +--------------------------------------------------------------------------------------------------+
// | File:        Clock.h                                                                             |
// | Description: Certificates are good for a time.                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Host.h"

#include <chrono>
#include <cstdint>

#include <mbedtls/platform.h>
#include <mbedtls/platform_time.h>

namespace updraft::legacy
{

// Certificates are good for a time. These clients run one thing after the other, so one clock at a time is enough.
class Clock
{
public:
    static void use(Host& host)
    {
        s_host = &host;
        mbedtls_platform_set_time(&Clock::now);
    }

    static mbedtls_time_t now(mbedtls_time_t* out)
    {
        const auto result =
            mbedtls_time_t(std::chrono::duration_cast<std::chrono::seconds>(s_host->now().time_since_epoch()).count());

        if (out)
        {
            *out = result;
        }

        return result;
    }

    static std::int64_t milliseconds() { return s_host ? s_host->uptimeSeconds() * 1000 : 0; }

private:
    static inline Host* s_host = nullptr;
};

} // namespace updraft::legacy
