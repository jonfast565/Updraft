// +--------------------------------------------------------------------------------------------------+
// | File:        Decoder.h                                                                           |
// | Description: Turns received packets back into pictures of a shared screen.                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Packet.h"
#include "updraft/desk/Pointer.h"

#include <string>

namespace updraft::desk
{

class UPDRAFT_DESK_EXPORT Decoder
{
public:
    virtual ~Decoder() = default;
    // The picture after this packet; null with a reason when it cannot be decoded (the caller asks for a key packet).
    virtual ImagePtr decode(const Packet& p, std::string* err) = 0;
};

} // namespace updraft::desk
