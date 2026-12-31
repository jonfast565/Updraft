// +--------------------------------------------------------------------------------------------------+
// | File:        Writer.h                                                                            |
// | Description: Writes what is in an archive below one folder.                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "MacFile.h"
#include "MacFolder.h"
#include "updraft/stuffit/StuffIt.h"

namespace updraft::macos9
{

// Writes what is in an archive below one folder. An archive is read from front to back, so the folders entered last are
// the ones that count.
class Writer : public legacy::StuffIt::Sink
{
public:
    explicit Writer(const MacFolder& to)
        : m_folders{ to }
    {}

    std::string begin(const legacy::StuffIt::Entry& e) override;

    std::unique_ptr<legacy::Stream> fork(const legacy::StuffIt::Entry&, legacy::StuffIt::Fork which) override
    {
        return MacFile::open(
            m_file, which == legacy::StuffIt::Fork::Data ? MacFile::Fork::Data : MacFile::Fork::Resource, true);
    }

    std::string end(const legacy::StuffIt::Entry& e) override
    {
        return describe(e) ? std::string() : "Cannot write " + e.path.back();
    }

private:
    bool describe(const legacy::StuffIt::Entry& e); // Finder flags and date

    std::vector<MacFolder> m_folders;
    FSSpec m_file = {};
};

} // namespace updraft::macos9
