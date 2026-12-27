// +--------------------------------------------------------------------------------------------------+
// | File:        Address.h                                                                           |
// | Description: An address as 16 bytes (IPv4 in the first 4) and its family; nullopt when `s` is no |
// |              full address.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <array>

namespace updraft::io
{

// An address as 16 bytes (IPv4 in the first 4) and its family; nullopt when `s` is no full address.
struct Address
{
    bool v6 = false;
    std::array<unsigned char, 16> bytes{};
};

} // namespace updraft::io
