#pragma once
#include "updraft/desk/Codec.h"
#include "updraft/desk/Types.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace updraft::desk
{

// What travels inside the sealed records. Numbers are little-endian; a message with a wrong length, an unknown kind or
// a value out of range is refused whole, and the session ends.
struct Messages
{
    static constexpr std::size_t kChunk = 256 * 1024;          // video data in one message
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

    struct Pace
    {
        int fps = 60;
    }; // pictures a second from now on: few while nobody looks

    // from the machine
    struct Welcome
    {
        Scope scope = Scope::View;
        bool macros = false;
        std::uint32_t seconds = 0; // left
        int display = 0;
        std::string backend;
        std::vector<Display> displays;
        bool lighter = false; // it takes Moves and Pace; false unless Ready asked, and then this is not sent at all
        bool pointerApart = false; // its pointer is not in the pictures, and comes as PointerLook and PointerAt
    };

    struct Video
    {
        std::uint32_t frame = 0;
        Codec codec = Codec::Tiles;
        bool key = false;
        int width = 0, height = 0;
        std::uint64_t captured = 0; // when, in microseconds of the machine's own clock
        std::uint32_t total = 0, offset = 0;
        std::string_view data; // into the parsed bytes
    };

    struct PointerLook
    {
        int width = 0, height = 0, hotX = 0, hotY = 0;
        std::string data;
    }; // PointerPack

    struct PointerAt
    {
        bool visible = false;
        double x = 0, y = 0;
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

    struct MacroState
    {
        bool running = false, paused = false;
        std::uint32_t steps = 0, of = 0;
        std::string reason;
    };

    // from either
    struct Bye
    {
        std::string reason;
    };
};

class UPDRAFT_DESK_EXPORT Wire
{
public:
    using Any =
        std::variant<Messages::Ready, InputEvent, Messages::Ack, Messages::NeedKey, Messages::Select, Messages::Ping,
                     Messages::PlayMacro, Messages::StopMacro, Messages::Welcome, Messages::Video, Messages::Pong,
                     Messages::Notice, Messages::MacroState, Messages::Bye, Messages::Moves, Messages::Pace,
                     Messages::PointerLook, Messages::PointerAt, Messages::Hold, Messages::Held>;
    static std::string encode(const Any& m);
    static std::optional<Any> decode(std::string_view bytes);
};

// Where the mouse was last, on each side: Moves holds only the differences.
class UPDRAFT_DESK_EXPORT Trail
{
public:
    std::pair<int, int> stepTo(double x, double y);
    std::optional<InputEvent> follow(int display, std::pair<int, int> step); // nothing: it leads off the display

private:
    static constexpr int kMost = 65535;
    int m_x = 0, m_y = 0;
};

} // namespace updraft::desk
