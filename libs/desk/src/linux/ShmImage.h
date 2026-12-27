// +--------------------------------------------------------------------------------------------------+
// | File:        ShmImage.h                                                                          |
// | Description: A picture of one monitor in memory shared with the X server.                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "X.h"

#include <X11/XKBlib.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/XShm.h>
#include <X11/extensions/XTest.h>
#include <X11/extensions/Xfixes.h>
#include <X11/keysym.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#include <cmath>
#include <cstring>

namespace updraft::desk
{

// A picture of one monitor in memory shared with the X server.
class ShmImage
{
public:
    ShmImage(const X& x, int width, int height);

    ~ShmImage();

    ShmImage(const ShmImage&) = delete;
    ShmImage& operator=(const ShmImage&) = delete;

    bool ok() const { return m_attached; }

    bool grab(int x, int y) { return XShmGetImage(m_x.d, m_x.root(), m_image, x, y, AllPlanes) != 0; }

    const std::uint8_t* data() const { return reinterpret_cast<const std::uint8_t*>(m_image->data); }

    int stride() const { return m_image->bytes_per_line; }

private:
    const X& m_x;
    XImage* m_image = nullptr;
    XShmSegmentInfo m_info{ 0, -1, nullptr, False };
    bool m_attached = false;
};

} // namespace updraft::desk
