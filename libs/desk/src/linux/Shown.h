// +--------------------------------------------------------------------------------------------------+
// | File:        Shown.h                                                                             |
// | Description: Where a plane shows its buffer, in the monitor's pixels.                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Rect.h"

#include <drm_fourcc.h>
#include <xf86drm.h>
#include <xf86drmMode.h>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <linux/dma-buf.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>
#include <cstdint>

namespace updraft::desk
{

// Where a plane shows its buffer, in the monitor's pixels.
struct Shown
{
    std::uint32_t buffer = 0;
    int x = 0;
    int y = 0;
    Rect part; // of the buffer
};

} // namespace updraft::desk
