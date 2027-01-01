// +--------------------------------------------------------------------------------------------------+
// | File:        MacDisk.h                                                                           |
// | Description: The disks of a Mac.                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PosixDisk.h"

#include <string>
#include <vector>

namespace updraft::files
{

// The disks of a Mac.
class MacDisk : public PosixDisk
{
public:
    using PosixDisk::PosixDisk;

    std::vector<std::string> fixed() const override;

    bool searched(const std::string& folder) const override;

    bool sameLetters() const override { return true; }

    void markForeign(const std::string& path) override;

protected:
    std::vector<std::string> volumes() const override { return mountedIn("/Volumes"); }

    std::int64_t madeAt(int folder, const char* name, const struct stat& st) const override;
    bool isHidden(const struct stat& st) const override;
    int renameNew(int from, const char* name, int to, const char* newName) const override;
};

} // namespace updraft::files
