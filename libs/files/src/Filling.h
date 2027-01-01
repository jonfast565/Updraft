// +--------------------------------------------------------------------------------------------------+
// | File:        Filling.h                                                                           |
// | Description: A file that arrives: it is filled under a name of its own beside its place and gets |
// |              its real one when all of it is there and right.                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Sha256.h"
#include "updraft/files/Disk.h"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

namespace updraft::files
{

// A file that arrives: it is filled under a name of its own beside its place and gets its real one when all of it is
// there and right.
class Filling
{
public:
    Filling(Disk& disk, std::string path, std::uint64_t number, std::size_t item);

    std::string begin(bool again); // opens it; what is there of it counts with `again`

    // What was there before has to be read once more, for the hash of the whole. False: done with that.
    bool recall(std::string* why);

    std::uint64_t size() const { return m_sink ? m_sink->size() : 0; }

    std::string add(std::string_view bytes);
    // `sha256`: "" = it was checked already.
    std::string finish(const std::string& sha256, bool replace, std::int64_t changed, const std::string& like = {});
    void drop();

    const std::string& filled() const { return m_filled; }

private:
    Disk& m_disk;
    std::string m_path;
    std::string m_filled;
    std::unique_ptr<Disk::Sink> m_sink;
    std::unique_ptr<Disk::Source> m_before;
    std::uint64_t m_recalled = 0;
    base::Sha256 m_hash;
};

} // namespace updraft::files
