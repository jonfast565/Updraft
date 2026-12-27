// +--------------------------------------------------------------------------------------------------+
// | File:        ServiceHandle.h                                                                     |
// | Description: Windows: a service manager handle that is closed when it goes out of scope.         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winevt.h>
#include <winsvc.h>
#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <utility>
#include <vector>
#endif

namespace updraft::agent
{

#ifdef _WIN32
class ServiceHandle
{
public:
    explicit ServiceHandle(SC_HANDLE h)
        : m_h(h)
    {}

    ~ServiceHandle()
    {
        if (m_h)
        {
            CloseServiceHandle(m_h);
        }
    }

    ServiceHandle(const ServiceHandle&) = delete;
    ServiceHandle& operator=(const ServiceHandle&) = delete;

    SC_HANDLE get() const { return m_h; }

    explicit operator bool() const { return m_h != nullptr; }

private:
    SC_HANDLE m_h;
};

#endif

} // namespace updraft::agent
