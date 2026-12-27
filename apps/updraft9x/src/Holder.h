// +--------------------------------------------------------------------------------------------------+
// | File:        Holder.h                                                                            |
// | Description: Lets go of a COM object.                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <windows.h>
#include <cstdio>
#include <cstring>
#include <objbase.h>
#include <shlobj.h>

namespace updraft::win9x
{

// Lets go of a COM object.
class Holder
{
public:
    explicit Holder(IUnknown* o)
        : m_object(o)
    {}

    ~Holder()
    {
        if (m_object)
        {
            m_object->Release();
        }
    }

    Holder(const Holder&) = delete;
    Holder& operator=(const Holder&) = delete;

private:
    IUnknown* m_object;
};

} // namespace updraft::win9x
