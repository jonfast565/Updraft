// +--------------------------------------------------------------------------------------------------+
// | File:        MacOSXDisks.h                                                                       |
// | Description: The disks of Mac OS X for the fleet's people.                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/DiskCalls.h"

#include <memory>
#include <string>
#include <vector>

struct stat;

namespace updraft::macosx
{

// The disks of Mac OS X for the fleet's people. Names are UTF-8. Only calls that Mac OS X 10.4 has. Resource forks stay
// where they are, as with the agent for newer systems.
class MacOSXDisks : public legacy::DiskCalls
{
public:
    std::vector<Thing> disks() const override { return { root() }; } // the others are in /Volumes

    std::string walk(const std::string& folder, const Each& each) const override;
    std::string look(const std::string& path, Thing* out) const override;
    std::unique_ptr<legacy::Stream> read(const std::string& path, std::uint64_t from, std::string* why) const override;
    std::unique_ptr<legacy::Stream> append(const std::string& path, std::string* why) override;
    std::string makeFolder(const std::string& path) override;
    std::string rename(const std::string& from, const std::string& to) override;
    std::string remove(const std::string& path) override;
    std::int64_t freeBytes(const std::string& path) const override;
    void date(const std::string& path, std::int64_t changed) override;
    void adopt(const std::string& from, const std::string& to) override;
    void open(const std::string& path) override;
    std::string rights(const std::string& path) const override;
    std::vector<std::string> fixed() const override;

private:
    static Thing root();
    static std::string code(int error); // of errno
    static Thing thing(const struct stat& st, const std::string& path, const std::string& name);
    static std::unique_ptr<legacy::Stream> stream(int fd, const char* how, std::uint64_t from, std::string* why);
};

} // namespace updraft::macosx
