#include "Decode.h"

#include "Encode.h"
#include "Kind.h"
#include "Reader.h"
#include "sound/DeviceNames.h"
#include "updraft/desk/Codecs.h"
#include "updraft/desk/Wire.h"
#include "updraft/sound/SoundPacker.h"

#include <cmath>

namespace updraft::desk
{

Decode::M::Ready Decode::ready(Reader& r)
{
    M::Ready ready;
    ready.fps = r.u8(60);

    r.check(ready.fps >= 1);

    const int n = r.u8(8);

    r.check(n >= 1);

    for (int i = 0; i < n; ++i)
    {
        ready.codecs.push_back(codec(r));
    }

    if (r.more())
    {
        ready.lighter = r.u8(1) == 1;
    }

    return ready;
}

InputEvent Decode::input(Reader& r)
{
    const int kind = r.u8(5);

    const auto button = [&r]
    {
        const int b = r.u8(4);

        return MouseButton(b);
    };

    switch (InputEvent::Kind(kind))
    {
    case InputEvent::Kind::Move:
    {
        const int d = r.u8(15);
        const double x = r.part();

        return InputEvent::move(d, x, r.part());
    }
    case InputEvent::Kind::Button:
    {
        const MouseButton mouseButton = button();

        return InputEvent::press(mouseButton, r.flag());
    }
    case InputEvent::Kind::Scroll:
    {
        const double dx = r.lines();

        return InputEvent::scroll(dx, r.lines());
    }
    case InputEvent::Kind::Key:
    {
        const auto number = r.num<std::uint16_t>();

        r.check(number >= 4 && number <= 0xE7);
        return InputEvent::key(number, r.flag());
    }
    case InputEvent::Kind::Text:
        return InputEvent::type(r.text(InputEvent::kMaxText));
    }

    r.check(false);
    return {};
}

Decode::M::Welcome Decode::welcome(Reader& r)
{
    M::Welcome welcome;
    welcome.scope = r.flag() ? Scope::Control : Scope::View;
    welcome.macros = r.flag();
    welcome.whyNot = r.text(40);
    welcome.seconds = r.num<std::uint32_t>();
    welcome.display = r.u8(15);
    welcome.backend = r.text(40);

    const int n = r.u8(16);
    for (int i = 0; i < n; ++i)
    {
        Display display;
        display.name = r.text(200);
        const auto width = r.num<std::uint32_t>(), height = r.num<std::uint32_t>();

        r.check(width <= 100000 && height <= 100000);
        display.width = int(width);
        display.height = int(height);
        display.primary = r.flag();
        welcome.displays.push_back(std::move(display));
    }

    if (r.more())
    {
        const int how = r.u8(2);

        r.check(how >= 1);
        welcome.lighter = true;
        welcome.pointerApart = how == 2;
    }

    return welcome;
}

Decode::M::Video Decode::video(Reader& r)
{
    M::Video video;
    video.frame = r.num<std::uint32_t>();
    video.codec = codec(r);
    video.key = r.flag();
    const auto number = r.num<std::uint32_t>(), h = r.num<std::uint32_t>();

    r.check(number <= Codecs::kMaxSide && h <= Codecs::kMaxSide && Codecs::validSize(int(number), int(h)));
    video.width = int(number);
    video.height = int(h);
    video.captured = r.num<std::uint64_t>();
    video.total = r.num<std::uint32_t>();
    video.offset = r.num<std::uint32_t>();
    video.data = r.rest();
    r.check(!video.data.empty() && video.data.size() <= M::kChunk && video.total <= M::kMaxVideo);
    r.check(video.offset <= video.total && video.data.size() <= video.total - video.offset);
    return video;
}

Decode::M::Moves Decode::moves(Reader& r)
{
    M::Moves moves;
    const int first = r.u8(Encode::kWithAck | 15);
    moves.display = first & ~Encode::kWithAck;

    r.check(moves.display <= 15);

    if (first & Encode::kWithAck)
    {
        moves.ack = r.num<std::uint32_t>();
        r.check(moves.ack != 0);
    }

    const int n = r.u8(int(M::kMaxSteps));

    r.check(n >= 1);

    for (int i = 0; i < n; ++i)
    {
        const int x = r.small();

        moves.steps.emplace_back(x, r.small());
    }

    return moves;
}

Decode::M::Pace Decode::pace(Reader& r)
{
    const M::Pace pace
    {
        r.u8(60)
    };

    r.check(pace.fps >= 1);
    return pace;
}

Decode::M::PointerLook Decode::pointerLook(Reader& r)
{
    M::PointerLook look;
    look.width = r.num<std::uint16_t>();
    look.height = r.num<std::uint16_t>();
    look.hotX = r.num<std::uint16_t>();
    look.hotY = r.num<std::uint16_t>();
    look.data = r.rest();

    r.check(look.width >= 1 && look.width <= M::kPointerSide && look.height >= 1 && look.height <= M::kPointerSide &&
            look.hotX < look.width && look.hotY < look.height && !look.data.empty());
    return look;
}

Decode::M::MacroState Decode::macroState(Reader& r)
{
    M::MacroState state;
    state.running = r.flag();
    state.paused = r.flag();
    state.steps = r.num<std::uint32_t>();
    state.of = r.num<std::uint32_t>();
    state.reason = r.text(80);

    return state;
}

SoundLine Decode::line(Reader& r)
{
    return SoundLine(r.u8(kSoundLines - 1));
}

Decode::M::SoundWish Decode::soundWish(Reader& r)
{
    M::SoundWish wish;
    wish.line = line(r);
    wish.on = r.flag();
    wish.device = r.text(DeviceNames::kId);

    return wish;
}

Decode::M::SoundOffer Decode::soundOffer(Reader& r)
{
    M::SoundOffer offer;

    for (std::string& why : offer.whyNot)
    {
        why = r.text(40);
    }

    for (auto* list : { &offer.speakers, &offer.microphones })
    {
        for (int n = r.u8(int(DeviceNames::kMost)); n > 0; --n)
        {
            sound::SoundDevice device;
            device.id = r.text(DeviceNames::kId);
            device.name = r.text(DeviceNames::kLongest);
            device.primary = r.flag();

            list->push_back(std::move(device));
        }
    }

    offer.there = true;
    return offer;
}

Decode::M::SoundState Decode::soundState(Reader& r)
{
    M::SoundState state;
    state.line = line(r);
    state.step = SoundStep(r.u8(int(SoundStep::On)));
    state.why = r.text(40);

    return state;
}

Decode::M::Sound Decode::sound(Reader& r)
{
    M::Sound sound;
    sound.line = line(r);
    sound.number = r.num<std::uint32_t>();
    sound.data = r.rest();

    r.check(!sound.data.empty() && sound.data.size() <= sound::SoundPacker::kLargest);
    return sound;
}

std::optional<Wire::Any> Decode::fromViewer(int kind, Reader& r)
{
    switch (kind)
    {
    case kReady:
        return ready(r);
    case kInput:
        return input(r);
    case kAck:
        return M::Ack
        {
            r.num<std::uint32_t>()
        };
    case kNeedKey:
        return M::NeedKey{};
    case kSelect:
        return M::Select
        {
            r.u8(15)
        };
    case kPing:
        return M::Ping
        {
            r.num<std::uint64_t>()
        };
    case kPlayMacro:
        return M::PlayMacro
        {
            r.text(65536)
        };
    case kStopMacro:
        return M::StopMacro{};
    case kMoves:
        return moves(r);
    case kPace:
        return pace(r);
    case kHold:
        return M::Hold
        {
            r.flag()
        };
    case kControl:
        return M::Control
        {
            r.flag()
        };
    case kSoundWish:
        return soundWish(r);
    case kSound:
        return sound(r); // from either
    default:
        return std::nullopt;
    }
}

std::optional<Wire::Any> Decode::fromMachine(int kind, Reader& r)
{
    switch (kind)
    {
    case kWelcome:
        return welcome(r);
    case kVideo:
        return video(r);
    case kPong:
        return M::Pong
        {
            r.num<std::uint64_t>()
        };
    case kNotice:
        return M::Notice
        {
            r.text(80)
        };
    case kMacroState:
        return macroState(r);
    case kBye:
        return M::Bye
        {
            r.text(80)
        };
    case kPointerLook:
        return pointerLook(r);
    case kPointerAt:
        return pointerAt(r);
    case kHeld:
        return M::Held
        {
            LocalInput(r.u8(int(LocalInput::Cannot)))
        };
    case kControlled:
        return M::Controlled
        {
            r.flag()
        };
    case kSoundOffer:
        return soundOffer(r);
    case kSoundState:
        return soundState(r);
    default:
        return std::nullopt;
    }
}

std::optional<Wire::Any> Decode::any(int kind, Reader& r)
{
    auto message = fromViewer(kind, r);

    return message ? std::move(message) : fromMachine(kind, r);
}

} // namespace updraft::desk
