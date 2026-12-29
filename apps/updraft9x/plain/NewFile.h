// +--------------------------------------------------------------------------------------------------+
// | File:        NewFile.h                                                                           |
// | Description: A file that is written, and is on the disk once it is closed.                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/plain_setup/SetupDisk.h"

#include <windows.h>

namespace updraft::plain_setup
{

// A file that is written, and is on the disk once it is closed.
class NewFile : public SetupDisk::Output
{
public:
    explicit NewFile(HANDLE file)
        : m_file(file)
    {}

    ~NewFile() override { close(); }

    bool write(std::string_view bytes) override
    {
        DWORD written = 0;

        return WriteFile(m_file, bytes.data(), DWORD(bytes.size()), &written, nullptr) && written == bytes.size();
    }

    bool close() override;

private:
    HANDLE m_file;
};

} // namespace updraft::plain_setup
