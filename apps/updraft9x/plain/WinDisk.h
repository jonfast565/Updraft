// +--------------------------------------------------------------------------------------------------+
// | File:        WinDisk.h                                                                           |
// | Description: The disks of a Windows computer.                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/plain_setup/SetupDisk.h"

#include <windows.h>

namespace updraft::plain_setup
{

// The disks of a Windows computer.
class WinDisk : public SetupDisk
{
public:
    std::string join(const std::string& folder, const std::string& path) const override;
    Kind kind(const std::string& path) const override;
    bool makeFolder(const std::string& path) override;
    bool removeFolder(const std::string& path) override;
    bool removeFile(const std::string& path) override;
    void removeLater(const std::string& path) override;
    bool move(const std::string& from, const std::string& to) override;
    std::vector<std::string> names(const std::string& folder) const override;
    std::int64_t freeBytes(const std::string& path) const override;
    std::unique_ptr<Output> create(const std::string& path) override;
    std::optional<std::string> read(const std::string& path, std::size_t longest) const override;

    static HANDLE open(const std::string& path);                 // to read; INVALID_HANDLE_VALUE when it can't be
    static std::string folderProblem(const std::string& folder); // "" or why nothing can be installed there
};

} // namespace updraft::plain_setup
