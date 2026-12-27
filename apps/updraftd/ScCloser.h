// +--------------------------------------------------------------------------------------------------+
// | File:        ScCloser.h                                                                          |
// | Description: Windows: closes a service control handle held by a smart pointer.                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <windows.h>
#include <objbase.h>
#include <shlobj.h>
#include <shobjidl.h>

struct ScCloser
{
    void operator()(SC_HANDLE h) const
    {
        if (h)
        {
            CloseServiceHandle(h);
        }
    }
};
