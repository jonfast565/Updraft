// +--------------------------------------------------------------------------------------------------+
// | File:        EventHandle.h                                                                       |
// | Description: Windows: an event log handle that is closed when it goes out of scope.              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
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
class EventHandle
{
public:
    explicit EventHandle(EVT_HANDLE h)
        : m_h(h)
    {}

    ~EventHandle()
    {
        if (m_h)
        {
            EvtClose(m_h);
        }
    }

    EventHandle(EventHandle&& o) noexcept
        : m_h(std::exchange(o.m_h, nullptr))
    {}

    EventHandle& operator=(EventHandle&&) = delete;

    EVT_HANDLE get() const { return m_h; }

    explicit operator bool() const { return m_h != nullptr; }

private:
    EVT_HANDLE m_h;
};

#endif

} // namespace updraft::agent
