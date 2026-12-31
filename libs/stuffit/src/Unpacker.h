// +--------------------------------------------------------------------------------------------------+
// | File:        Unpacker.h                                                                          |
// | Description: Takes the files of a StuffIt archive out one by one, choosing the method for each   |
// |              and counting against limits.                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "stuffit/ForkWriter.h"
#include "stuffit/PackedFile.h"
#include "updraft/stuffit/StuffIt.h"

namespace updraft::legacy
{

class Unpacker
{
public:
    Unpacker(StuffIt::Sink& to, const StuffIt::Limits& limits, const stuffit::PackedFork::Tick& tick)
        : m_to(to),
          m_limits(limits),
          m_tick(tick)
    {}

    std::string take(Stream& archive, const stuffit::PackedFile& file);

private:
    using Method = bool (*)(stuffit::PackedFork&, stuffit::ForkWriter&);

    static Method method(int number);

    std::string fork(Stream& archive, const StuffIt::Entry& e, StuffIt::Fork which,
                     const stuffit::PackedFile::Fork& packed, std::uint32_t size);

    static constexpr int kArsenic = 15;
    StuffIt::Sink& m_to;
    const StuffIt::Limits& m_limits;
    const stuffit::PackedFork::Tick& m_tick;
    int m_entries = 0;
    std::uint64_t m_bytes = 0;
};

} // namespace updraft::legacy
