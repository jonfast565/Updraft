#include "WinSource.h"

#include "WinDisk.h"

namespace updraft::plain_setup
{

WinSource::WinSource(const std::string& path)
    : m_file(WinDisk::open(path))
{
    if (m_file != INVALID_HANDLE_VALUE)
    {
        m_size = std::int64_t(GetFileSize(m_file, nullptr)); // of at most 4 GB
    }
}

WinSource::~WinSource()
{
    close();
}

void WinSource::close()
{
    if (m_file != INVALID_HANDLE_VALUE)
    {
        CloseHandle(m_file);
        m_file = INVALID_HANDLE_VALUE;
        m_size = 0;
    }
}

std::optional<std::string> WinSource::read(std::int64_t at, std::size_t count)
{
    if (at < 0 || at > m_size || std::int64_t(count) > m_size - at)
    {
        return std::nullopt;
    }

    LONG high = LONG(at >> 32);
    std::string out(count, '\0');
    DWORD got = 0;

    SetFilePointer(m_file, LONG(at & 0xffffffff), &high, FILE_BEGIN);
    return ReadFile(m_file, out.data(), DWORD(count), &got, nullptr) && got == count ? std::optional(out)
                                                                                     : std::nullopt;
}

} // namespace updraft::plain_setup
