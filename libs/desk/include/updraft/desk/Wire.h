#pragma once
#include "updraft/desk/Codec.h"
#include "updraft/desk/Types.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace updraft::desk {

// What travels inside the sealed records. Numbers are little-endian; a message with a wrong length, an unknown kind or
// a value out of range is refused whole, and the session ends.
struct Messages {
    static constexpr std::size_t kChunk = 256 * 1024;                 // video data in one message
    static constexpr std::size_t kMaxVideo = 96 * 1024 * 1024;        // one packet, all its chunks
    static constexpr std::size_t kMaxMessage = kChunk + 1024;         // plain; the relay's limit is a little more

    // from the viewer
    struct Ready { std::vector<Codec> codecs; int fps = 60; };
    struct Ack { std::uint32_t frame = 0; };
    struct NeedKey {};
    struct Select { int display = 0; };
    struct Ping { std::uint64_t stamp = 0; };
    struct PlayMacro { std::string json; };
    struct StopMacro {};
    // from the machine
    struct Welcome {
        Scope scope = Scope::View;
        bool macros = false;
        std::uint32_t seconds = 0;   // left
        int display = 0;
        std::string backend;
        std::vector<Display> displays;
    };
    struct Video {
        std::uint32_t frame = 0;
        Codec codec = Codec::Tiles;
        bool key = false;
        int width = 0, height = 0;
        std::uint64_t captured = 0;  // when, in microseconds of the machine's own clock
        std::uint32_t total = 0, offset = 0;
        std::string_view data;       // into the parsed bytes
    };
    struct Pong { std::uint64_t stamp = 0; };
    struct Notice { std::string code; };   // "view-only", "paused", ... : something the viewer should show
    struct MacroState { bool running = false, paused = false; std::uint32_t steps = 0, of = 0; std::string reason; };
    // from either
    struct Bye { std::string reason; };
};

class UPDRAFT_DESK_EXPORT Wire {
public:
    using Any = std::variant<Messages::Ready, InputEvent, Messages::Ack, Messages::NeedKey, Messages::Select, Messages::Ping, Messages::PlayMacro,
                             Messages::StopMacro, Messages::Welcome, Messages::Video, Messages::Pong, Messages::Notice, Messages::MacroState, Messages::Bye>;
    static std::string encode(const Any &m);
    static std::optional<Any> decode(std::string_view bytes);
};

} // namespace updraft::desk
