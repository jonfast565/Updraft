// +--------------------------------------------------------------------------------------------------+
// | File:        SitMaker.h                                                                          |
// | Description: Packs a file or folder for old Macs.                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/installers/Job.h"
#include "updraft/packager/Finding.h"
#include "updraft/stuffit/StuffItWriter.h"

#include <cstdint>
#include <filesystem>
#include <string>

namespace updraft::packager
{

// Packs a file or folder for old Macs. On a Mac the files keep their resource forks, types and icons; elsewhere there
// are none to keep.
class SitMaker
{
public:
    explicit SitMaker(const installers::Job& job)
        : m_job(job)
    {}

    std::string write(const Finding& found, const std::string& name, const std::string& file); // "" or why not

private:
    using Item = legacy::StuffItWriter::Item;

    std::string take(const std::filesystem::path& from, const std::string& name, Item* item);
    std::string takeFolder(const std::filesystem::path& from, Item* item);
    std::string takeFile(const std::filesystem::path& from, Item* item);
    legacy::StuffItWriter::Fork forkOf(const std::string& file, std::uint64_t size);
    static std::uint32_t dateOf(const std::filesystem::path& path); // seconds since 1904
    static void takeFinderInfo(const std::string& file, Item* item);

    const installers::Job& m_job;
    std::int64_t m_total = 0;
    std::int64_t m_done = 0;
};

} // namespace updraft::packager
