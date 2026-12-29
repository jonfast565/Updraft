// +--------------------------------------------------------------------------------------------------+
// | File:        MsiFile.h                                                                           |
// | Description: An .msi in the making, in a folder of its own: runs the programs of msitools.       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "MsiTexts.h"

#include "updraft/installers/Job.h"
#include "updraft/installers/Layout.h"

#include <string>
#include <vector>

namespace updraft::installers
{

// An .msi in the making, in a folder of its own: runs the programs of msitools.
class MsiFile
{
public:
    MsiFile(std::string folder, const Job& job)
        : m_folder(std::move(folder)),
          m_job(job)
    {}

    static std::string tool(const std::string& name); // where it is, or ""

    std::string gather(const Layout& layout); // links to the files, and the icon. "" or why not
    std::string make(const Layout& layout, const std::string& script, const MsiTexts& texts); // the same

    std::string sources() const { return m_folder + "/files"; }

    std::string icon() const { return m_icon; }

    std::string path() const { return m_folder + "/made.msi"; }

private:
    std::string run(const std::string& program, const std::vector<std::string>& args, std::string* output) const;
    std::string put(const PackedFile& file, const std::string& to) const;
    std::string fill(const std::string& table, const MsiTexts& texts) const;
    std::string load(const std::string& table, const std::string& rows) const;
    std::string leavePath() const;
    std::string describe(const Layout& layout) const;
    static std::string iconFile(const std::string& png); // an .ico with one picture

    std::string m_folder;
    std::string m_icon;
    const Job& m_job;
};

} // namespace updraft::installers
