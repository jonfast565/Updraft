// +--------------------------------------------------------------------------------------------------+
// | File:        Nudge.h                                                                             |
// | Description: System 6 has no call that brings a program to the front.                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "MacSystem.h"

#include <cstdio>
#include <LowMem.h>

namespace updraft::macos9
{

// System 6 has no call that brings a program to the front. With MultiFinder it beeps, and marks Updraft in the Apple
// menu, as long as the question stands.
class Nudge
{
public:
    Nudge()
        : m_note()
    {
        constexpr short kNotification = 8; // Apple's nmType

        m_note.qType = kNotification;
        m_note.nmMark = 1;
        m_note.nmSound = reinterpret_cast<Handle>(-1); // the system's own
        m_there = MacSystem::before7() && NMInstall(&m_note) == noErr;
    }

    ~Nudge()
    {
        if (m_there)
        {
            NMRemove(&m_note);
        }
    }

    Nudge(const Nudge&) = delete;
    Nudge& operator=(const Nudge&) = delete;

private:
    NMRec m_note;
    bool m_there = false;
};

} // namespace updraft::macos9
