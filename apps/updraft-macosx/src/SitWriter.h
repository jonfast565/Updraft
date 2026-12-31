// +--------------------------------------------------------------------------------------------------+
// | File:        SitWriter.h                                                                         |
// | Description: Writes what is in a StuffIt archive into a new folder, with resource forks, types   |
// |              and dates.                                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/stuffit/StuffIt.h"

#include <string>

namespace updraft::macosx
{

// Writes what is in a StuffIt archive into a new folder, with resource forks, types and dates.
class SitWriter : public legacy::StuffIt::Sink
{
public:
    explicit SitWriter(std::string folder)
        : m_folder(std::move(folder))
    {}

    std::string begin(const legacy::StuffIt::Entry& entry) override;
    std::unique_ptr<legacy::Stream> fork(const legacy::StuffIt::Entry& entry, legacy::StuffIt::Fork which) override;
    std::string end(const legacy::StuffIt::Entry& entry) override;

private:
    std::string pathOf(const legacy::StuffIt::Entry& entry) const;
    static bool describe(const std::string& path, const legacy::StuffIt::Entry& entry);
    static bool isProgram(const std::string& path);
    std::string m_folder;
};

} // namespace updraft::macosx
