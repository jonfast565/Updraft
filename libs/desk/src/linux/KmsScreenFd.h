// +--------------------------------------------------------------------------------------------------+
// | File:        KmsScreenFd.h                                                                       |
// | Description: Linux: a file descriptor for a picture of the screen, closed when it goes out of    |
// |              scope.                                                                              |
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

struct KmsScreenFd
{
    int fd = -1;

    ~KmsScreenFd()
    {
        if (fd >= 0)
        {
            ::close(fd);
        }
    }
};

} // namespace updraft::desk
