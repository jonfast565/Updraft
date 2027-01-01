// +--------------------------------------------------------------------------------------------------+
// | File:        Wire.h                                                                              |
// | Description: Turns the messages of a screen sharing session into bytes and back.                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/InputEvent.h"
#include "updraft/desk/Messages.h"

#include <optional>
#include <string>
#include <string_view>
#include <variant>

namespace updraft::desk
{

class UPDRAFT_DESK_EXPORT Wire
{
public:
    using Any = std::variant<Messages::Ready, InputEvent, Messages::Ack, Messages::NeedKey, Messages::Select,
                             Messages::Ping, Messages::PlayMacro, Messages::StopMacro, Messages::Welcome,
                             Messages::Video, Messages::Pong, Messages::Notice, Messages::MacroState, Messages::Bye,
                             Messages::Moves, Messages::Pace, Messages::PointerLook, Messages::PointerAt,
                             Messages::Hold, Messages::Held, Messages::Control, Messages::Controlled,
                             Messages::SoundWish, Messages::SoundOffer, Messages::SoundState, Messages::Sound>;
    static std::string encode(const Any& m);
    static std::optional<Any> decode(std::string_view bytes);
};

} // namespace updraft::desk
