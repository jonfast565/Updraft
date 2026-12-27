// +--------------------------------------------------------------------------------------------------+
// | File:        Pair.h                                                                              |
// | Description: The two ends of a remote desktop handshake, host and viewer, with the keys each one |
// |              derives.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Channel.h"

#include <cstring>

using namespace updraft;
using namespace updraft::desk;

struct Pair
{
    Handshake::KeyPair h = Handshake::KeyPair::make();
    Handshake::KeyPair v = Handshake::KeyPair::make();
    Handshake::Keys host = *Handshake::host(h, v.publicKey, "t");
    Handshake::Keys viewer = *Handshake::viewer(v, h.publicKey, "t");
};
