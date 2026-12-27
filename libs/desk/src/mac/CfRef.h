// +--------------------------------------------------------------------------------------------------+
// | File:        CfRef.h                                                                             |
// | Description: On a Mac, a Core Foundation reference that is released when it goes out of scope.   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <CoreVideo/CoreVideo.h>
#include <Foundation/Foundation.h>
#include <VideoToolbox/VideoToolbox.h>

namespace updraft::desk
{

template <class T>
class CfRef
{
public:
    CfRef() = default;

    explicit CfRef(T r)
        : m_ref(r)
    {}

    ~CfRef() { reset(); }

    CfRef(const CfRef&) = delete;
    CfRef& operator=(const CfRef&) = delete;

    void reset()
    {
        if (m_ref)
        {
            CFRelease(m_ref);
        }

        m_ref = nullptr;
    }

    T get() const { return m_ref; }

    T* out()
    {
        reset();
        return &m_ref;
    }

private:
    T m_ref = nullptr;
};

} // namespace updraft::desk
