// +--------------------------------------------------------------------------------------------------+
// | File:        Release.h                                                                           |
// | Description: On a Mac, the deleter that releases the Core Foundation objects used for the        |
// |              Keychain.                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>

namespace updraft::secret_store
{

struct Release
{
    void operator()(CFTypeRef r) const
    {
        if (r)
        {
            CFRelease(r);
        }
    }
};

} // namespace updraft::secret_store
