// +--------------------------------------------------------------------------------------------------+
// | File:        WindowsSource.h                                                                     |
// | Description: An open file, read at any place.                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Opened.h"
#include "updraft/files/Disk.h"

#include <windows.h>
#include <cstddef>

namespace updraft::files
{

// An open file, read at any place.
class WindowsSource : public Disk::Source
{
public:
    static constexpr std::uint64_t kEpoch = 116'444'736'000'000'000ULL; // 1970 in Windows' time, which has 100 ns

    static std::uint64_t whole(DWORD high, DWORD low) { return (std::uint64_t(high) << 32) | low; }

    static std::int64_t millis(const FILETIME& t)
    {
        const std::uint64_t ticks = whole(t.dwHighDateTime, t.dwLowDateTime);

        return ticks > kEpoch ? std::int64_t((ticks - kEpoch) / 10'000) : 0;
    }

public:
    WindowsSource(HANDLE h, const BY_HANDLE_FILE_INFORMATION& info)
        : m_file(h),
          m_size(whole(info.nFileSizeHigh, info.nFileSizeLow)),
          m_changed(millis(info.ftLastWriteTime))
    {}

    std::uint64_t size() const override { return m_size; }

    std::int64_t changed() const override { return m_changed; }

    bool read(std::uint64_t at, std::size_t most, std::string* out) override;

private:
    Opened m_file;
    std::uint64_t m_size;
    std::int64_t m_changed;
};

} // namespace updraft::files
