// +--------------------------------------------------------------------------------------------------+
// | File:        Messages.h                                                                          |
// | Description: What travels inside the sealed records.                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Codec.h"
#include "updraft/desk/Display.h"
#include "updraft/desk/LocalInput.h"
#include "updraft/desk/SoundLine.h"
#include "updraft/desk/SoundStep.h"
#include "updraft/sound/SoundDevice.h"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace updraft::desk
{

// What travels inside the sealed records. Numbers are little-endian; a message with a wrong length, an unknown kind or
// a value out of range is refused whole, and the session ends.
struct Messages
{
    static constexpr std::size_t kChunk = 256 * 1024;          // video data in one message
    static constexpr std::size_t kSoundChunk = 32 * 1024;      // while there is sound, which must not wait long
    static constexpr std::size_t kMaxVideo = 96 * 1024 * 1024; // one packet, all its chunks
    static constexpr std::size_t kMaxSteps = 64;               // in one Moves
    static constexpr int kPointerSide = 256;                   // a pointer's picture, at most
    static constexpr std::size_t kMaxMessage = kChunk + 1024;  // plain; the relay's limit is a little more

    // from the viewer
    struct Ready
    {
        std::vector<Codec> codecs;
        int fps = 60;
        bool lighter = false;
    }; // lighter: a wish, see Welcome

    struct Ack
    {
        std::uint32_t frame = 0;
    };

    struct NeedKey
    {};

    struct Select
    {
        int display = 0;
    };

    struct Ping
    {
        std::uint64_t stamp = 0;
    };

    struct PlayMacro
    {
        std::string json;
    };

    struct StopMacro
    {};

    // Only to a machine that said `lighter`. Movements in one message, in 1/65535 of the display (Trail).
    struct Moves
    {
        int display = 0;
        std::uint32_t ack = 0;
        std::vector<std::pair<int, int>> steps;
    }; // ack: a picture too, 0 = none

    struct Hold
    {
        bool on = false;
    }; // whether the person's own mouse and keyboard are to be held (HostSession::Options::hold)

    struct Control
    {
        bool on = false;
    }; // take control, or give it back: input counts only in between

    struct Pace
    {
        int fps = 60;
    }; // pictures a second from now on: few while nobody looks

    struct SoundWish
    {
        SoundLine line = SoundLine::Machine;
        bool on = false;
        std::string device; // the machine's, of SoundOffer; "" = its own choice
    };

    // from the machine
    struct Welcome
    {
        Scope scope = Scope::View; // Control: it may be taken, at any time
        bool macros = false;
        std::uint32_t seconds = 0; // left
        int display = 0;
        std::string backend;
        std::vector<Display> displays;
        bool lighter = false; // it takes Moves and Pace; false unless Ready asked, and then this is not sent at all
        bool pointerApart = false; // its pointer is not in the pictures, and comes as PointerLook and PointerAt
        std::string whyNot;        // control can't be taken: "control-off", "only-see", "no-permission", ...
    };

    struct Video
    {
        std::uint32_t frame = 0;
        Codec codec = Codec::Tiles;
        bool key = false;
        int width = 0;
        int height = 0;
        std::uint64_t captured = 0; // when, in microseconds of the machine's own clock
        std::uint32_t total = 0;
        std::uint32_t offset = 0;
        std::string_view data; // into the parsed bytes
    };

    struct PointerLook
    {
        int width = 0;
        int height = 0;
        int hotX = 0;
        int hotY = 0;
        std::string data;
    }; // PointerPack

    struct PointerAt
    {
        bool visible = false;
        double x = 0;
        double y = 0;
    }; // where the viewer did not put it

    struct Pong
    {
        std::uint64_t stamp = 0;
    };

    struct Notice
    {
        std::string code;
    }; // "view-only", "paused", ... : something the viewer should show

    struct Held
    {
        LocalInput state = LocalInput::Free;
    }; // what became of it, at each change

    struct Controlled
    {
        bool on = false;
    }; // who has control now: the answer to each Control, and when it changes by itself

    struct MacroState
    {
        bool running = false;
        bool paused = false;
        std::uint32_t steps = 0;
        std::uint32_t of = 0;
        std::string reason;
    };

    // What sound there can be; comes some time after the first Welcome.
    struct SoundOffer
    {
        std::array<std::string, kSoundLines>
            whyNot;                               // by SoundLine: "sound-off", "no-device", ...; "" = can be asked for
        std::vector<sound::SoundDevice> speakers; // only where they may be used
        std::vector<sound::SoundDevice> microphones;
        bool there = false; // it came; not sent
    };

    // At each change of a line.
    struct SoundState
    {
        SoundLine line = SoundLine::Machine;
        SoundStep step = SoundStep::Off;
        std::string why; // Off without the viewer having said so
    };

    // from either
    struct Sound
    {
        SoundLine line = SoundLine::Machine;
        std::uint32_t number = 0; // goes up by one with each packet of the line
        std::string data;         // Opus, 20 ms
    };

    struct Bye
    {
        std::string reason;
    };
};

} // namespace updraft::desk
