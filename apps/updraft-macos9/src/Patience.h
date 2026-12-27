// +--------------------------------------------------------------------------------------------------+
// | File:        Patience.h                                                                          |
// | Description: The same, and nobody has to be there.                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "CancelKeys.h"

#include <Dialogs.h>

namespace updraft::macos9
{

// The same, and nobody has to be there.
class Patience
{
public:
    static void begin(int seconds)
    {
        s_until = TickCount() + unsigned(seconds) * 60;
        s_over = false;
    }

    static bool over() { return s_over; }

    static pascal Boolean filter(DialogPtr dialog, EventRecord* e, short* item)
    {
        s_over = TickCount() > s_until;

        if (s_over)
        {
            *item = CancelKeys::kCancel;
        }

        return s_over || CancelKeys::filter(dialog, e, item);
    }

private:
    static inline unsigned long s_until = 0;
    static inline bool s_over = false;
};

} // namespace updraft::macos9
