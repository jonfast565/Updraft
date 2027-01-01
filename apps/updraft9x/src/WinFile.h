// +--------------------------------------------------------------------------------------------------+
// | File:        WinFile.h                                                                           |
// | Description: An open file by its handle: also beyond 2 GB, which the C library of Windows 95     |
// |              can't do.                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/stuffit/Stream.h"

#include <windows.h>

namespace updraft::win9x
{

// An open file by its handle: also beyond 2 GB, which the C library of Windows 95 can't do.
class WinFile : public legacy::Stream
{
public:
    explicit WinFile(HANDLE file)
        : m_file(file)
    {}

    ~WinFile() override { finish(); }

    std::ptrdiff_t read(char* to, std::size_t max) override
    {
        DWORD n = 0;

        return m_file && ReadFile(m_file, to, DWORD(max), &n, nullptr) ? std::ptrdiff_t(n) : -1;
    }

    bool write(const char* from, std::size_t count) override
    {
        DWORD n = 0;

        return m_file && WriteFile(m_file, from, DWORD(count), &n, nullptr) && n == count;
    }

    bool finish() override
    {
        const HANDLE file = m_file;

        m_file = nullptr;

        // of one that is only read there is nothing to write, and Windows says so
        const bool there = file && (FlushFileBuffers(file) || GetLastError() == ERROR_ACCESS_DENIED);

        return file && CloseHandle(file) && there;
    }

private:
    HANDLE m_file;
};

} // namespace updraft::win9x
