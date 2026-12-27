// +--------------------------------------------------------------------------------------------------+
// | File:        ComApartment.h                                                                      |
// | Description: Windows: COM set up on the current thread for as long as the object lives.          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#include <oleauto.h>
#include <wbemidl.h>
#include <wrl/client.h>
#include <string>
#endif

namespace updraft::agent
{

#ifdef _WIN32
class ComApartment
{
public:
    ComApartment()
        : m_mine(SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)))
    {}

    ~ComApartment()
    {
        if (m_mine)
        {
            CoUninitialize();
        }
    }

    ComApartment(const ComApartment&) = delete;
    ComApartment& operator=(const ComApartment&) = delete;

private:
    bool m_mine;
};

#endif

} // namespace updraft::agent
