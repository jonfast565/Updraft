// +--------------------------------------------------------------------------------------------------+
// | File:        Packet.h                                                                            |
// | Description: One encoded picture of a screen, or what changed in it, as it is sent.              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Codec.h"

#include <string>

namespace updraft::desk
{

struct Packet
{
    Codec codec = Codec::Tiles;
    bool key = false; // decodes without the packets before it
    int width = 0;
    int height = 0;
    std::string data;
};

} // namespace updraft::desk
