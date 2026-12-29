// +--------------------------------------------------------------------------------------------------+
// | File:        SetupWriter.h                                                                       |
// | Description: Writes a setup program (.exe): Updraft's own small one with the files behind it.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/installers/Export.h"
#include "updraft/installers/Job.h"
#include "updraft/installers/Layout.h"
#include "updraft/plain_setup/SetupList.h"

#include <string>

namespace updraft::installers
{

// Writes a setup program (.exe): Updraft's own small one with the files behind it. It needs nothing on the computer it
// runs on, and nothing of Updraft stays there but the uninstaller.
class UPDRAFT_INSTALLERS_EXPORT SetupWriter
{
public:
    static std::string missing(); // "" or why this build can't make one
    static std::string write(const Layout& layout, const std::string& file, const Job& job = {}); // "" or why not

    // The same with another program than the one in this build (apps/updraft9x/plain).
    static std::string write(const Layout& layout, std::string program, const std::string& file, const Job& job);

private:
    static plain_setup::SetupList listOf(const Layout& layout, std::vector<PackedFile> files);
    static std::string pack(const std::vector<PackedFile>& files, const std::string& to, const Job& job);
};

} // namespace updraft::installers
