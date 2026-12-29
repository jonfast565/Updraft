// +--------------------------------------------------------------------------------------------------+
// | File:        MacStage.h                                                                          |
// | Description: Puts the files of a layout into a folder as they are to be on the Mac, for Apple's  |
// |              tools to pack.                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/installers/Job.h"
#include "updraft/installers/Layout.h"

#include <cstdint>
#include <string>

namespace updraft::installers
{

// Puts the files of a layout into a folder as they are to be on the Mac, for Apple's tools to pack.
class MacStage
{
public:
    MacStage(const Layout& layout, const Job& job)
        : m_layout(layout),
          m_job(job)
    {}

    // Into `root` as if that were the start volume, with what the terminal finds. "" or why not.
    std::string install(const std::string& root);
    std::string copyTo(const std::string& folder); // only the files; `folder` is made

private:
    std::string put(const PackedFile& file, const std::string& to);
    std::string write(const PackedFile& file, const std::string& to);

    const Layout& m_layout;
    const Job& m_job;
    std::int64_t m_done = 0;
};

} // namespace updraft::installers
