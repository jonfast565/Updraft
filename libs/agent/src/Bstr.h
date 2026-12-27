// +--------------------------------------------------------------------------------------------------+
// | File:        Bstr.h                                                                              |
// | Description: Windows: a COM string that is freed when it goes out of scope.                      |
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
class Bstr
{
public:
    explicit Bstr(const std::wstring& s)
        : m_s(SysAllocStringLen(s.data(), UINT(s.size())))
    {}

    ~Bstr() { SysFreeString(m_s); }

    Bstr(const Bstr&) = delete;
    Bstr& operator=(const Bstr&) = delete;

    BSTR get() const { return m_s; }

private:
    BSTR m_s;
};

#endif

} // namespace updraft::agent
