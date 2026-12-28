#include "InFront.h"

#include "MacSystem.h"

// Not in Retro68's own headers; from Inside Macintosh.
#ifdef __m68k__
extern "C" pascal OSErr GetFrontProcess(ProcessSerialNumber* front)
    M68K_INLINE(0x70FF, 0x2F00, 0x3F3C, 0x0039, 0xA88F); // with a -1 more than it says
#else
extern "C" pascal OSErr GetFrontProcess(ProcessSerialNumber* front);
#endif

namespace updraft::macos9
{

InFront::InFront(const std::function<void(EventRecord&)>& onEvent)
{
    if (MacSystem::before7() || ours())
    {
        return;
    }

    ProcessSerialNumber self = {};

    m_moved =
        GetFrontProcess(&m_before) == noErr && GetCurrentProcess(&self) == noErr && SetFrontProcess(&self) == noErr;

    EventRecord event;
    for (int i = 0; m_moved && i < 60 && !ours(); ++i) // it happens when the other one gives the processor back
    {
        if (WaitNextEvent(everyEvent, &event, 2, nullptr) && onEvent)
        {
            onEvent(event);
        }
    }
}

InFront::~InFront()
{
    if (m_moved)
    {
        SetFrontProcess(&m_before);
    }
}

bool InFront::ours()
{
    ProcessSerialNumber self = {};
    ProcessSerialNumber front = {};
    Boolean same = false;

    return GetCurrentProcess(&self) == noErr && GetFrontProcess(&front) == noErr &&
           SameProcess(&self, &front, &same) == noErr && same;
}

} // namespace updraft::macos9
