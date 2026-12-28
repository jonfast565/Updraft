#include "Queue.h"

#include <MixedMode.h>
#include <Files.h>
#include <Events.h>
#include <LowMem.h>
#include <OSUtils.h>
#include <Resources.h>
#include <TextUtils.h>
#include <Timer.h>

namespace updraft::macos9
{

EvQElPtr Queue::add(short what, long message)
{
#ifdef __m68k__
    register long event asm("a0") = what;
    register long result asm("d0") = message;
    asm volatile(".short 0xA12F" : "+a"(event), "+d"(result) : : "d1", "d2", "a1", "cc", "memory");

    return short(result) == noErr ? reinterpret_cast<EvQElPtr>(event) : nullptr;
#else
    EvQElPtr event = nullptr;

    return PPostEvent(what, message, &event) == noErr ? event : nullptr;
#endif
}

} // namespace updraft::macos9
