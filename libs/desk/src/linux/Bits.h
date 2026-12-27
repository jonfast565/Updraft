// +--------------------------------------------------------------------------------------------------+
// | File:        Bits.h                                                                              |
// | Description: Linux: a set of key and button codes, as an input device answers for what it has or |
// |              holds down.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cerrno>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <cstddef>

namespace updraft::desk
{

struct Bits
{
    static constexpr std::size_t kLong = 8 * sizeof(unsigned long);

    unsigned long words[KEY_MAX / kLong + 1] = {};

    bool has(int code) const { return (words[std::size_t(code) / kLong] >> (std::size_t(code) % kLong)) & 1; }

    bool any() const;
};

} // namespace updraft::desk
