// +--------------------------------------------------------------------------------------------------+
// | File:        Ace.h                                                                               |
// | Description: Windows NT: one entry of an access control list, read and written as bytes.         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace updraft::legacy
{

struct Ace
{
    using Bytes = std::string_view;
    static constexpr std::size_t kAceHead = 8;
    static std::string little(std::uint32_t n, int bytes);

    static constexpr int kAllowed = 0;
    static constexpr int kDenied = 1;
    static constexpr int kOnlyBelow = 8; // it is for what is in a folder, not for this
    int type = 0;
    int flags = 0;
    std::uint32_t mask = 0;
    Bytes who;

    static std::string allow(Bytes sid, std::uint32_t mask)
    {
        return little(kAllowed, 2) + little(std::uint32_t(kAceHead + sid.size()), 2) + little(mask, 4) +
               std::string(sid);
    }
};

} // namespace updraft::legacy
