// +--------------------------------------------------------------------------------------------------+
// | File:        Com.h                                                                               |
// | Description: Keeps COM's multi-threaded apartment for the life of the process, so our own        |
// |              threads can use COM objects, and pass them on, without each entering and leaving    |
// |              it.                                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <windows.h>

#include <combaseapi.h>
#include <wrl/client.h>

namespace updraft::desk
{

using Microsoft::WRL::ComPtr;

// Keeps COM's multi-threaded apartment for the life of the process, so our own threads can use COM objects, and pass
// them on, without each entering and leaving it.
class Com
{
public:
    static bool ready()
    {
        static const bool ok = []
        {
            CO_MTA_USAGE_COOKIE cookie = nullptr;

            return SUCCEEDED(CoIncrementMTAUsage(&cookie));
        }();

        return ok;
    }
};

} // namespace updraft::desk
