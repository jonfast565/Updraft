// +--------------------------------------------------------------------------------------------------+
// | File:        RiscDisks.h                                                                         |
// | Description: The discs of RISC OS for the fleet's people.                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/DiskCalls.h"

#include <memory>
#include <string>
#include <vector>

namespace updraft::riscos
{

// The discs of RISC OS for the fleet's people. A file that arrives gets the type its name stands for. What is no name
// of one file never gets to the system: "*" would stand for the first that fits, and "<Wimp$ScrapDir>" for a place.
class RiscDisks : public legacy::DiskCalls
{
public:
    std::vector<Thing> disks() const override;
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
    static bool plain(const std::string& path);      // the whole path of one thing on a disc
    static std::string top(const std::string& path); // "SDFS::RISCOSpi.$"
    static std::string leaf(const std::string& path);
    static std::string code(); // of the C library's last problem
};

} // namespace updraft::riscos
