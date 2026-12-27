// +--------------------------------------------------------------------------------------------------+
// | File:        ChannelBytes.h                                                                      |
// | Description: Views text as the unsigned bytes that the secure channel's cryptography calls take. |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <sodium.h>
#include <cstdio>
#include <string>
#include <string_view>

namespace updraft::sealed
{

class ChannelBytes
{
public:
    static const unsigned char* u(std::string_view s) { return reinterpret_cast<const unsigned char*>(s.data()); }

    static unsigned char* u(std::string& s) { return reinterpret_cast<unsigned char*>(s.data()); }
};

} // namespace updraft::sealed
