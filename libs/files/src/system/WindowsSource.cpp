#include "WindowsSource.h"

#include <windows.h>
#include <cstddef>
#include <cstdint>
#include <string>

namespace updraft::files
{

bool WindowsSource::read(std::uint64_t at, std::size_t most, std::string* out)
{
    OVERLAPPED where{};
    where.Offset = DWORD(at);
    where.OffsetHigh = DWORD(at >> 32);

    DWORD n = 0;

    out->resize(most);

    const bool good = ReadFile(m_file.get(), out->data(), DWORD(most), &n, &where) != 0;
    const bool atEnd = !good && GetLastError() == ERROR_HANDLE_EOF;

    out->resize(good ? n : 0);
    return good || atEnd;
}

} // namespace updraft::files
