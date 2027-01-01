// +--------------------------------------------------------------------------------------------------+
// | File:        WinDisks.h                                                                          |
// | Description: The disks of Windows 3.1 to 8.1 for the fleet's people.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "WinComputer.h"
#include "updraft/legacy/DiskCalls.h"

#include <memory>
#include <string>
#include <vector>
#include <windows.h>

namespace updraft::win9x
{

// The disks of Windows 3.1 to 8.1 for the fleet's people. Names are in Windows' own 8-bit characters: one with others
// in it is shown, and can't be reached. What is no name of a file never gets to Windows, whose older versions stop at
// "C:\CON\CON".
class WinDisks : public legacy::DiskCalls
{
public:
    explicit WinDisks(const WinComputer& computer)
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
    std::string rights(const std::string& path) const override;
    bool shortNames(const std::string& folder) const override;
    std::vector<std::string> fixed() const override;

private:
    static std::string code(DWORD error);
    static bool isDisk(const std::string& path);        // "C:\"
    static std::string barred(const std::string& path); // a code, or "": Windows may be asked about it

    static std::string done(BOOL worked) { return worked ? std::string() : code(GetLastError()); }

    static Thing thing(const WIN32_FIND_DATAA& found);
    static std::unique_ptr<legacy::Stream> stream(const std::string& path, DWORD access, DWORD how, std::uint64_t from,
                                                  std::string* why);

    const WinComputer& m_computer;
};

} // namespace updraft::win9x
