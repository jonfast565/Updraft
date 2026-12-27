// +--------------------------------------------------------------------------------------------------+
// | File:        SodiumBytes.h                                                                       |
// | Description: Gives text to libsodium as the unsigned bytes it asks for.                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <sodium.h>
#include <string>
#include <string_view>

namespace updraft::base
{

class SodiumBytes
{
public:
    static const unsigned char* u(std::string_view s) { return reinterpret_cast<const unsigned char*>(s.data()); }

    static unsigned char* u(std::string& s) { return reinterpret_cast<unsigned char*>(s.data()); }
};

} // namespace updraft::base
