// +--------------------------------------------------------------------------------------------------+
// | File:        KmsScreenMonitor.h                                                                  |
// | Description: Linux: one monitor of a display card, as the kernel reports it.                     |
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
#include <cstdint>
#include <string>

namespace updraft::desk
{

struct KmsScreenMonitor
{
    int card = -1; // which of m_cards
    std::uint32_t crtc = 0;
    std::string name;
    int width = 0;
    int height = 0;
};

} // namespace updraft::desk
