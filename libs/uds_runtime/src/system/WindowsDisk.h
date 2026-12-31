// +--------------------------------------------------------------------------------------------------+
// | File:        WindowsDisk.h                                                                       |
// | Description: Windows: by path, after Place looked at the way there.                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Disk.h"

#include <memory>
#include <string>
#include <vector>

namespace updraft::uds
{

// Windows: by path, after Place looked at the way there.
class WindowsDisk : public Disk
{
public:
    bool setMode(const std::string& path, int mode) const override;
    bool makePath(const std::string& dir) const override;
    bool removeEmptyDir(const std::string& dir) const override;
    bool renameOver(const std::string& from, const std::string& to, std::string* err) const override;
    bool removeFileOrLink(const std::string& path) const override;
    bool copy(const std::string& from, const std::string& to, bool rootOwned, std::string* err) const override;
    bool syncFile(const std::string& path, std::string* err) const override;
    std::vector<std::string> list(const std::string& dir, bool* ok) const override;
    bool onlyParkedFiles(const std::string& dir) const override;
    bool deleteAtReboot(const std::string& path) const override;
    std::string readLink(const std::string& path) const override;
    bool makeSymlink(const std::string& target, const std::string& linkPath, std::string* err) const override;
    bool rightsOf(const std::string& path, Files::Rights* out, std::string* err) const override;
    bool shareFolder(const std::string& dir, std::string* err) const override;
    bool removeFolder(const std::string& dir, std::string* err) const override;
    std::unique_ptr<FileSource> source(const std::string& path) const override;
};

} // namespace updraft::uds
