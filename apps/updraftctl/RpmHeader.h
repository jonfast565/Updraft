// +--------------------------------------------------------------------------------------------------+
// | File:        RpmHeader.h                                                                         |
// | Description: Builds the binary header of an rpm package, tag by tag, with its region entry.      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "RpmType.h"

#include <cstdint>
#include <string>
#include <vector>

namespace updraft::nativepkg
{

class RpmHeader
{
public:
    static void be16(std::string& b, std::uint16_t v)
    {
        b += char(v >> 8);
        b += char(v & 0xff);
    }

    static void be32(std::string& b, std::uint32_t v)
    {
        be16(b, std::uint16_t(v >> 16));
        be16(b, std::uint16_t(v & 0xffff));
    }

public:
    void string(int tag, const std::string& v, bool i18n = false) { put(tag, i18n ? kI18n : kString, 1, v + '\0'); }

    void strings(int tag, const std::vector<std::string>& v);

    void int32(int tag, const std::vector<std::uint32_t>& v);

    void int16(int tag, const std::vector<std::uint16_t>& v);

    void bin(int tag, const std::string& v) { put(tag, kBin, int(v.size()), v); }

    // regionTag: 62 (signature header) or 63 (main header). The region entry makes rpm treat the header as one signed
    // unit.
    std::string build(int regionTag) const;

private:
    struct Entry
    {
        int tag;
        int type;
        int count;
        std::string data;
    };

    void put(int tag, int type, int count, const std::string& d) { m_entries.push_back({ tag, type, count, d }); }

    std::vector<Entry> m_entries;
};

} // namespace updraft::nativepkg

using namespace updraft;
