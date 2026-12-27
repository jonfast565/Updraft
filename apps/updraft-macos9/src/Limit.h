// +--------------------------------------------------------------------------------------------------+
// | File:        Limit.h                                                                             |
// | Description: AppleScript calls this now and then while a script runs.                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "AppleScript.h"
#include "Mixed.h"

#include <AppleEvents.h>
#include <Events.h>
#include <functional>

namespace updraft::macos9
{

// AppleScript calls this now and then while a script runs. Its own version gives other programs time and lets a person
// stop the script with Command-period; this one adds the publisher's time limit.
class Limit
{
public:
    Limit(AppleScript& as, int seconds, const std::function<void()>& idle)
        : m_end(TickCount() + static_cast<unsigned long>(seconds) * 60),
          m_idle(idle)
    {
        as.getActive(as.instance(), &m_usual, &m_usualRefCon);
        as.setActive(as.instance(), Mixed::routine(&Limit::active, kInfo), reinterpret_cast<long>(this));
    }

    bool passed() const { return m_passed; }

private:
    static constexpr unsigned long kInfo = 0xe0; // Pascal: a 2-byte result, one 4-byte parameter

    static pascal OSErr active(long refCon)
    {
        Limit& self = *reinterpret_cast<Limit*>(refCon);

        if (static_cast<long>(TickCount() - self.m_end) >= 0)
        {
            self.m_passed = true;
            return userCanceledErr;
        }

        self.m_idle();

        if (!self.m_usual)
        {
            return noErr;
        }

#ifdef __m68k__
        return reinterpret_cast<pascal OSErr (*)(long)>(self.m_usual)(self.m_usualRefCon);
#else
        return static_cast<OSErr>(CallUniversalProc(self.m_usual, kInfo, self.m_usualRefCon));
#endif
    }

    unsigned long m_end;
    const std::function<void()>& m_idle;
    bool m_passed = false;
    UniversalProcPtr m_usual = nullptr;
    long m_usualRefCon = 0;
};

} // namespace updraft::macos9
