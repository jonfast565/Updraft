// +--------------------------------------------------------------------------------------------------+
// | File:        Drop.h                                                                              |
// | Description: A kernel object that is given back with its own call.                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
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

namespace updraft::desk
{

// A kernel object that is given back with its own call.
template <class T, void (*Free)(T*)>
struct Drop
{
    void operator()(T* p) const { Free(p); }
};

} // namespace updraft::desk
