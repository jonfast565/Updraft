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
    // `program` is a file: apps/updraft-plain-setup as it was built. "" or why not.
    static std::string write(const Layout& layout, const std::string& program, const std::string& file,
                             const Job& job = {});

private:
    static plain_setup::SetupList listOf(const Layout& layout, std::vector<PackedFile> files);
    static std::string pack(const std::vector<PackedFile>& files, const std::string& to, const Job& job);
};

} // namespace updraft::installers
