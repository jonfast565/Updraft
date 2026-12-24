#pragma once
#include "MacFile.h"

#include <MixedMode.h>

namespace updraft::macos9 {

// A library of the system's that may be missing: looked up while the program runs, so Updraft opens without it.
class SharedLibrary {
public:
    explicit SharedLibrary(const char *library)
    {
        Str255 name, error;
        Ptr entry;
        MacFile::pstring(library, name);
        m_there = GetSharedLibrary(name, 'pwpc', kReferenceCFrag, &m_library, &entry, error) == noErr;
    }
    template <typename F> bool find(const char *symbol, F &function) const
    {
        Str255 name;
        Ptr address = nullptr;
        SymClass kind;
        MacFile::pstring(symbol, name);
        if (!m_there || FindSymbol(m_library, name, &address, &kind) != noErr) return false;
        function = reinterpret_cast<F>(address);
        return true;
    }

private:
    ConnectionID m_library = nullptr;
    bool m_there = false;
};

} // namespace updraft::macos9
