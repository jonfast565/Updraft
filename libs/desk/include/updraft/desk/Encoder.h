// +--------------------------------------------------------------------------------------------------+
// | File:        Encoder.h                                                                           |
// | Description: Turns captured frames of a screen into packets to send.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Codec.h"
#include "updraft/desk/EncodeSettings.h"
#include "updraft/desk/Frame.h"
#include "updraft/desk/Packet.h"

#include <optional>
#include <string>

namespace updraft::desk
{

class UPDRAFT_DESK_EXPORT Encoder
{
public:
    virtual ~Encoder() = default;
    virtual Codec codec() const = 0;
    virtual void configure(const EncodeSettings& s) = 0;
    // A packet with empty data means nothing changed. A new size starts with a key packet by itself.
    virtual std::optional<Packet> encode(const Frame& frame, bool key, std::string* err) = 0;
};

} // namespace updraft::desk
