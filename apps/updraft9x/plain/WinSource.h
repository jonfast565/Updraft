// +--------------------------------------------------------------------------------------------------+
// | File:        WinSource.h                                                                         |
// | Description: This program's own file.                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/plain_setup/SetupSource.h"

#include <windows.h>

namespace updraft::plain_setup
{

// This program's own file. Nobody can change it while it is open here.
class WinSource : public SetupSource
{
public:
    explicit WinSource(const std::string& path);
    ~WinSource() override;
    WinSource(const WinSource&) = delete;
    WinSource& operator=(const WinSource&) = delete;

    void close(); // so that the file can be moved

    std::int64_t size() const override { return m_size; }

    std::optional<std::string> read(std::int64_t at, std::size_t count) override;

private:
    HANDLE m_file;
    std::int64_t m_size = 0;
};

} // namespace updraft::plain_setup
