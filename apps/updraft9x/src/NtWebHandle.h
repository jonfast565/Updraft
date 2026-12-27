// +--------------------------------------------------------------------------------------------------+
// | File:        NtWebHandle.h                                                                       |
// | Description: Closed with this object.                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "WinHttp.h"

#include <cstdlib>
#include <utility>
#include <winhttp.h>

namespace updraft::win9x
{

// Closed with this object.
class NtWebHandle
{
public:
    NtWebHandle(const WinHttp& w, HINTERNET h)
        : m_w(w),
          m_h(h)
    {}

    ~NtWebHandle()
    {
        if (m_h)
        {
            m_w.close(m_h);
        }
    }

    NtWebHandle(NtWebHandle&& o) noexcept
        : m_w(o.m_w),
          m_h(std::exchange(o.m_h, nullptr))
    {}

    NtWebHandle(const NtWebHandle&) = delete;
    NtWebHandle& operator=(const NtWebHandle&) = delete;

    operator HINTERNET() const { return m_h; }

private:
    const WinHttp& m_w;
    HINTERNET m_h;
};

} // namespace updraft::win9x
