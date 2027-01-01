// +--------------------------------------------------------------------------------------------------+
// | File:        Encode.h                                                                            |
// | Description: Writes each kind of screen sharing message as bytes.                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Kind.h"
#include "updraft/desk/InputEvent.h"
#include "updraft/desk/Messages.h"
#include "Writer.h"

#include <cmath>

namespace updraft::desk
{

struct Encode
{
    using M = Messages;
    static constexpr int kWithAck = 0x80; // in the display's byte of Moves

    std::string operator()(const M::Ready& m) const;

    std::string operator()(const InputEvent& e) const;

    std::string operator()(const M::Ack& m) const { return Writer(kAck).u32(m.frame).take(); }

    std::string operator()(const M::NeedKey&) const { return Writer(kNeedKey).take(); }

    std::string operator()(const M::Select& m) const { return Writer(kSelect).u8(std::uint8_t(m.display)).take(); }

    std::string operator()(const M::Ping& m) const { return Writer(kPing).u64(m.stamp).take(); }

    std::string operator()(const M::PlayMacro& m) const { return Writer(kPlayMacro).text(m.json).take(); }

    std::string operator()(const M::StopMacro&) const { return Writer(kStopMacro).take(); }

    std::string operator()(const M::Welcome& m) const;

    std::string operator()(const M::Video& m) const;

    std::string operator()(const M::Pong& m) const { return Writer(kPong).u64(m.stamp).take(); }

    std::string operator()(const M::Notice& m) const { return Writer(kNotice).text(m.code).take(); }

    std::string operator()(const M::MacroState& m) const
    {
        return Writer(kMacroState).u8(m.running).u8(m.paused).u32(m.steps).u32(m.of).text(m.reason).take();
    }

    std::string operator()(const M::Bye& m) const { return Writer(kBye).text(m.reason).take(); }

    std::string operator()(const M::Moves& m) const;

    std::string operator()(const M::Pace& m) const { return Writer(kPace).u8(std::uint8_t(m.fps)).take(); }

    std::string operator()(const M::Hold& m) const { return Writer(kHold).u8(m.on).take(); }

    std::string operator()(const M::Held& m) const { return Writer(kHeld).u8(std::uint8_t(m.state)).take(); }

    std::string operator()(const M::Control& m) const { return Writer(kControl).u8(m.on).take(); }

    std::string operator()(const M::Controlled& m) const { return Writer(kControlled).u8(m.on).take(); }

    std::string operator()(const M::SoundWish& m) const
    {
        return Writer(kSoundWish).u8(std::uint8_t(m.line)).u8(m.on).text(m.device).take();
    }

    std::string operator()(const M::SoundOffer& m) const;

    std::string operator()(const M::SoundState& m) const
    {
        return Writer(kSoundState).u8(std::uint8_t(m.line)).u8(std::uint8_t(m.step)).text(m.why).take();
    }

    std::string operator()(const M::Sound& m) const
    {
        return Writer(kSound).u8(std::uint8_t(m.line)).u32(m.number).raw(m.data).take();
    }

    std::string operator()(const M::PointerLook& m) const;

    std::string operator()(const M::PointerAt& m) const
    {
        return Writer(kPointerAt).u8(m.visible).u32(Writer::part(m.x)).u32(Writer::part(m.y)).take();
    }
};

} // namespace updraft::desk
