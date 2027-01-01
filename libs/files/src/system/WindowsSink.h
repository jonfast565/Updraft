// +--------------------------------------------------------------------------------------------------+
// | File:        WindowsSink.h                                                                       |
// | Description: A file that is being filled.                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Opened.h"
#include "updraft/files/Disk.h"

#include <windows.h>

namespace updraft::files
{

// A file that is being filled.
class WindowsSink : public Disk::Sink
{
public:
    WindowsSink(HANDLE h, std::uint64_t size)
        : m_file(h),
          m_size(size)
    {}

    std::uint64_t size() const override { return m_size; }

    bool write(std::string_view bytes) override
    {
        DWORD n = 0;
        const bool good =
            WriteFile(m_file.get(), bytes.data(), DWORD(bytes.size()), &n, nullptr) != 0 && n == bytes.size();

        m_size += n;
        return good;
    }

    bool close() override
    {
        const bool kept = !m_file.ok() || FlushFileBuffers(m_file.get()) != 0;

        m_file.close();
        return kept;
    }

private:
    Opened m_file;
    std::uint64_t m_size;
};

} // namespace updraft::files
