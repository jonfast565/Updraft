// +--------------------------------------------------------------------------------------------------+
// | File:        Mixed.h                                                                             |
// | Description: A function of this program as the system calls it.                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <MixedMode.h>

namespace updraft::macos9
{

// A function of this program as the system calls it.
class Mixed
{
public:
    template <typename F>
    static UniversalProcPtr routine(F* function, [[maybe_unused]] unsigned long kind)
    {
#ifdef __m68k__
        return reinterpret_cast<UniversalProcPtr>(function);
#else
        return NewRoutineDescriptor(reinterpret_cast<ProcPtr>(function), kind, GetCurrentArchitecture());
#endif
    }
};

} // namespace updraft::macos9
