// +--------------------------------------------------------------------------------------------------+
// | File:        SystemCall.h                                                                        |
// | Description: A function that not every Mac OS X has, or that today's headers no longer name:     |
// |              null where it is missing.                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <dlfcn.h>

namespace updraft::macosx
{

// A function that not every Mac OS X has, or that today's headers no longer name: null where it is missing.
struct SystemCall
{
    template <class F>
    static F* find(const char* name)
    {
        return reinterpret_cast<F*>(dlsym(RTLD_DEFAULT, name));
    }
};

} // namespace updraft::macosx
