// +--------------------------------------------------------------------------------------------------+
// | File:        LateCurl.h                                                                          |
// | Description: libcurl for the one-file installer on Linux, loaded when something is asked over    |
// |              the network: only an activation does that, and a computer without the library has   |
// |              to be able to start the installer.                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <curl/curl.h>

// libcurl for the one-file installer on Linux, loaded when something is asked over the network: only an activation does
// that, and a computer without the library has to be able to start the installer. Without it every call fails.
class LateCurl
{
public:
    // A function of the library, null when there is none.
    template <typename Function>
    static Function* find(const char* name, Function*)
    {
        return reinterpret_cast<Function*>(symbol(name));
    }

private:
    static void* symbol(const char* name);
};
