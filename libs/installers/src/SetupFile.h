// +--------------------------------------------------------------------------------------------------+
// | File:        SetupFile.h                                                                         |
// | Description: A setup program on this computer's disk.                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/plain_setup/SetupSource.h"

#include <fstream>
#include <string>

namespace updraft::installers
{

// A setup program on this computer's disk.
class SetupFile : public plain_setup::SetupSource
{
public:
    explicit SetupFile(const std::string& path);

    std::int64_t size() const override { return m_size; }

    std::optional<std::string> read(std::int64_t at, std::size_t count) override;

private:
    std::ifstream m_file;
    std::int64_t m_size = 0;
};

} // namespace updraft::installers
