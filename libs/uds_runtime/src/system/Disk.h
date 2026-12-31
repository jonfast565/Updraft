// +--------------------------------------------------------------------------------------------------+
// | File:        Disk.h                                                                              |
// | Description: What Files asks of the system: one step on the disk each, by a class for each way.  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "FileSource.h"
#include "updraft/uds/Files.h"

#include <memory>
#include <string>
#include <vector>

namespace updraft::uds
{

// What Files asks of the system: one step on the disk each, by a class for each way. Every change in an administrator's
// process goes through Place, here as well. What the steps are for, and in which order, is said by Files.
class Disk
{
public:
    Disk() = default;
    Disk(const Disk&) = delete;
    Disk& operator=(const Disk&) = delete;
    virtual ~Disk() = default;

    static const Disk& here();

    virtual bool setMode(const std::string& path, int mode) const = 0;
    virtual bool makePath(const std::string& dir) const = 0;
    virtual bool removeEmptyDir(const std::string& dir) const = 0;
    virtual bool renameOver(const std::string& from, const std::string& to, std::string* err) const = 0;
    virtual bool removeFileOrLink(const std::string& path) const = 0;
    virtual bool copy(const std::string& from, const std::string& to, bool rootOwned, std::string* err) const = 0;
    virtual bool syncFile(const std::string& path, std::string* err) const = 0;
    virtual std::vector<std::string> list(const std::string& dir, bool* ok) const = 0;

    virtual bool onlyParkedFiles(const std::string&) const { return false; }

    virtual bool deleteAtReboot(const std::string&) const { return false; }

    virtual std::string readLink(const std::string& path) const = 0;
    virtual bool makeSymlink(const std::string& target, const std::string& linkPath, std::string* err) const = 0;
    virtual bool rightsOf(const std::string& path, Files::Rights* out, std::string* err) const = 0;
    virtual bool shareFolder(const std::string& dir, std::string* err) const = 0;
    virtual bool removeFolder(const std::string& dir, std::string* err) const = 0;
    virtual std::unique_ptr<FileSource> source(const std::string& path) const = 0;

protected:
    static bool fail(std::string* err, const std::string& why) { return Files::fail(err, why); }
};

} // namespace updraft::uds
