// +--------------------------------------------------------------------------------------------------+
// | File:        TarPacker.h                                                                         |
// | Description: Packs files into a tar archive as a .deb holds them: each path starts with "./".    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PackedStream.h"
#include "updraft/installers/Job.h"
#include "updraft/installers/PackedFile.h"
#include "updraft/package/TarWriter.h"

#include <string>

namespace updraft::installers
{

// Packs files into a tar archive as a .deb holds them: each path starts with "./".
class TarPacker
{
public:
    // `total`: how many bytes there will be, for whoever waits.
    TarPacker(std::string out, bool compressed, std::int64_t total, const Job& job);

    std::string add(const PackedFile& file); // "" or why not
    std::string finish();

    const std::string& sums() const { return m_sums; } // of the files, as md5sum prints them

private:
    std::string addPlace(const PackedFile& file); // a folder or a link
    std::string addFile(const PackedFile& file);

    std::string failed() const { return m_job.stopped() ? "cancelled" : "cannot write " + m_out; }

    std::string m_out;
    const Job& m_job;
    PackedStream m_stream;
    pkg::TarWriter m_tar;
    std::string m_sums;
    std::int64_t m_total;
    std::int64_t m_done = 0;
};

} // namespace updraft::installers
