// +--------------------------------------------------------------------------------------------------+
// | File:        Mac9Disks.h                                                                         |
// | Description: The disks of a classic Mac for the fleet's people.                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Mac9Computer.h"
#include "MacFile.h"
#include "updraft/legacy/DiskCalls.h"

#include <memory>
#include <string>
#include <vector>

namespace updraft::macos9
{

// The disks of a classic Mac for the fleet's people. A file with a resource fork, or whose type says more than its
// name, is read as a MacBinary, so that nothing of it is lost. A path may have 254 characters.
class Mac9Disks : public legacy::DiskCalls
{
public:
    explicit Mac9Disks(const Mac9Computer& computer)
        : m_computer(computer)
    {}

    std::vector<Thing> disks() const override;
    std::string walk(const std::string& folder, const Each& each) const override;
    std::string look(const std::string& path, Thing* out) const override;
    std::unique_ptr<legacy::Stream> read(const std::string& path, std::uint64_t from, std::string* why) const override;
    std::unique_ptr<legacy::Stream> append(const std::string& path, std::string* why) override;
    std::string makeFolder(const std::string& path) override;
    std::string rename(const std::string& from, const std::string& to) override;
    std::string remove(const std::string& path) override;

    std::int64_t freeBytes(const std::string& path) const override { return m_computer.freeBytes(path); }

    void date(const std::string& path, std::int64_t changed) override;
    void adopt(const std::string& from, const std::string& to) override;
    void open(const std::string& path) override; // with the type and the program that its name stands for
    std::string rights(const std::string& path) const override;
    std::vector<std::string> fixed() const override;

private:
    static std::string code(OSErr error);

    static bool isDisk(const std::string& path) { return path.find(':') == std::string::npos; }

    static OSErr about(const std::string& path, CInfoPBRec* out, FSSpec* spec);
    static Thing thing(const FSSpec& spec, const CInfoPBRec& about);
    static bool isMore(const CInfoPBRec& about); // than its data fork

    const Mac9Computer& m_computer;
};

} // namespace updraft::macos9
