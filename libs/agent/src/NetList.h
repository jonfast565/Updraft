// +--------------------------------------------------------------------------------------------------+
// | File:        NetList.h                                                                           |
// | Description: What a Net function gave, freed with it.                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <lm.h>
#include <sddl.h>
#include <chrono>
#include <optional>
#include <set>
#include <string>
#include <vector>
#endif

namespace updraft::agent
{

#ifdef _WIN32
// What a Net function gave, freed with it.
template <class T>
class NetList
{
public:
    ~NetList()
    {
        if (m_data)
        {
            NetApiBufferFree(m_data);
        }
    }

    NetList() = default;
    NetList(const NetList&) = delete;
    NetList& operator=(const NetList&) = delete;

    LPBYTE* into() { return reinterpret_cast<LPBYTE*>(&m_data); }

    const T* begin() const { return m_data; }

    const T* end() const { return m_data ? m_data + count : nullptr; }

    DWORD count = 0;

private:
    T* m_data = nullptr;
};

#endif

} // namespace updraft::agent
