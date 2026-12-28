// +--------------------------------------------------------------------------------------------------+
// | File:        StuffIt5Archive.h                                                                   |
// | Description: StuffIt 5 to 7: https://github.com/mietek/theunarchiver/wiki/StuffIt5Format         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Archive.h"
#include "ForkWriter.h"
#include "PackedFile.h"

namespace updraft::legacy::stuffit
{

// StuffIt 5 to 7: https://github.com/mietek/theunarchiver/wiki/StuffIt5Format
class StuffIt5Archive : public Archive
{
public:
    static constexpr std::size_t kStart = 98;

    static bool is(std::string_view s)
    {
        return s.size() >= kStart && s.substr(0, 16) == "StuffIt (c)1997-" && s.substr(20, 16) == " Aladdin Systems";
    }

    StuffIt5Archive(Stream& from, std::string_view start)
        : Archive(from, std::uint32_t(start.size())),
          m_next(number(start, 88, 4))
    {
        m_size = number(start, 84, 4);
    }

protected:
    std::string read(Header* header) override;

private:
    static bool whole(std::string h)
    {
        const std::uint32_t crc = number(h, 32, 2);

        h[32] = h[33] = 0;
        return ForkWriter::crc16(0, h.data(), h.size()) == crc;
    }

    std::string file(const std::string& h, PackedFile* f);

    std::uint32_t m_next; // where the next header is, 0 = right here
    int m_version = 1;
};

} // namespace updraft::legacy::stuffit
