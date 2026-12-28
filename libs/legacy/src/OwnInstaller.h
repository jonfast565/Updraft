// +--------------------------------------------------------------------------------------------------+
// | File:        OwnInstaller.h                                                                      |
// | Description: The client's own .msi, where Windows Installer put the client there: a newer one    |
// |              replaces it, and the one before is put back when that doesn't work.                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Version.h"
#include "updraft/legacy/Host.h"

#include <string>

namespace updraft::legacy
{

// The client's own .msi, where Windows Installer put the client there: a newer one replaces it, and the one before is
// put back when that doesn't work. Each is kept in a folder of the client's, because Windows Installer's own copy has
// no files in it before Windows 7.
class OwnInstaller
{
public:
    OwnInstaller(Host& host, std::string folder);

    static constexpr const char* kSuffix = "-msi"; // as in updraftctl's --windows-installer
    static std::string platform(const Host& host); // of the package that replaces this client

    std::string file(const base::Version& version) const;                             // where that one's is kept
    std::string keep(const std::string& package, const base::Version& version) const; // "" or why not
    void drop(const base::Version& version) const;
    std::string copyClient(const std::string& to) const; // the program that runs now, into that folder

    enum class Way
    {
        Forward,
        Back
    };
    std::string run(const base::Version& version, Way way, bool* restart) const; // the kept one: "" or why not

private:
    std::string copy(const std::string& from, const std::string& to) const;

    Host& m_host;
    std::string m_folder;
};

} // namespace updraft::legacy
