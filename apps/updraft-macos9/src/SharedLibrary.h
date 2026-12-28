// +--------------------------------------------------------------------------------------------------+
// | File:        SharedLibrary.h                                                                     |
// | Description: A library of the system's that may be missing: looked up while the program runs, so |
// |              Updraft opens without it.                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "MacFile.h"

#include <MixedMode.h>

namespace updraft::macos9
{

// A library of the system's that may be missing: looked up while the program runs, so Updraft opens without it.
class SharedLibrary
{
public:
    explicit SharedLibrary(const char* library)
    {
#ifdef __m68k__
        (void)library; // 68K programs reach the system through traps
#else
        Str255 name;
        Str255 error;
        Ptr entry;

        MacFile::pstring(library, name);
        m_there = GetSharedLibrary(name, 'pwpc', kReferenceCFrag, &m_library, &entry, error) == noErr;
#endif
    }

    template <typename F>
    bool find(const char* symbol, F& function) const
    {
#ifdef __m68k__
        return (void)symbol, (void)function, m_there;
#else
        Str255 name;
        Ptr address = nullptr;
        SymClass kind;

        MacFile::pstring(symbol, name);

        if (!m_there || FindSymbol(m_library, name, &address, &kind) != noErr)
        {
            return false;
        }

        function = reinterpret_cast<F>(address);
        return true;
#endif
    }

private:
#ifndef __m68k__
    ConnectionID m_library = nullptr;
#endif
    bool m_there = false;
};

} // namespace updraft::macos9
