// +--------------------------------------------------------------------------------------------------+
// | File:        Owned.h                                                                             |
// | Description: Something of Core Foundation's, let go with this object.                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdio>
#include <cstdlib>
#include <CoreServices/CoreServices.h>
#include <SystemConfiguration/SystemConfiguration.h>

namespace updraft::macosx
{

// Something of Core Foundation's, let go with this object.
template <typename T>
class Owned
{
public:
    explicit Owned(T it = nullptr)
        : m_it(it)
    {}

    ~Owned()
    {
        if (m_it)
        {
            CFRelease(m_it);
        }
    }

    Owned(const Owned&) = delete;
    Owned& operator=(const Owned&) = delete;

    T get() const { return m_it; }

    explicit operator bool() const { return m_it != nullptr; }

private:
    T m_it;
};

} // namespace updraft::macosx
