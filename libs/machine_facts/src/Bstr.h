// +--------------------------------------------------------------------------------------------------+
// | File:        Bstr.h                                                                              |
// | Description: Windows: a COM string that is freed when it goes out of scope.                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <windows.h>
#include <objbase.h>
#include <oleauto.h>
#include <wbemidl.h>
#include <wrl/client.h>
#include <string>

namespace updraft::agent
{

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

} // namespace updraft::agent
