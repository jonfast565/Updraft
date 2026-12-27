// +--------------------------------------------------------------------------------------------------+
// | File:        Api.h                                                                               |
// | Description: The pseudoconsole is part of Windows 10 1809 and later: looked up, so the agent     |
// |              still starts on older ones.                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <windows.h>

namespace updraft::terminal
{

// The pseudoconsole is part of Windows 10 1809 and later: looked up, so the agent still starts on older ones.
struct Api
{
    using Create = HRESULT(WINAPI*)(COORD, HANDLE, HANDLE, DWORD, void**);
    using Resize = HRESULT(WINAPI*)(void*, COORD);
    using Close = void(WINAPI*)(void*);
    Create create = nullptr;
    Resize resize = nullptr;
    Close close = nullptr;

    static const Api& get();

    bool ok() const { return create && resize && close; }
};

} // namespace updraft::terminal
