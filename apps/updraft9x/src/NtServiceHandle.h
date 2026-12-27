// +--------------------------------------------------------------------------------------------------+
// | File:        NtServiceHandle.h                                                                   |
// | Description: Windows NT: a service control handle that is closed when it goes out of scope.      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Services.h"

namespace updraft::win9x
{

class NtServiceHandle
{
public:
    NtServiceHandle(const Services& s, SC_HANDLE h)
        : m_s(s),
          m_h(h)
    {}

    ~NtServiceHandle()
    {
        if (m_h)
        {
            m_s.close(m_h);
        }
    }

    NtServiceHandle(const NtServiceHandle&) = delete;
    NtServiceHandle& operator=(const NtServiceHandle&) = delete;

    operator SC_HANDLE() const { return m_h; }

private:
    const Services& m_s;
    SC_HANDLE m_h;
};

} // namespace updraft::win9x
