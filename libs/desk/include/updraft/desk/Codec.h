#pragma once
#include "updraft/desk/Types.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::desk
{

// RunTiles: what the clients for old systems send (libs/legacy); agents never offer it.
// KeptTiles: Tiles for lighter sessions, which both sides have to agree on.
enum class Codec : std::uint8_t
{
    Tiles = 1,
    H264 = 2,
    RunTiles = 3,
    KeptTiles = 4
};

struct Packet
{
    Codec codec = Codec::Tiles;
    bool key = false; // decodes without the packets before it
    int width = 0, height = 0;
    std::string data;
};

struct EncodeSettings
{
    int bitrate = 12'000'000; // bits a second (H264)
    int fps = 60;
};

class UPDRAFT_DESK_EXPORT Encoder
{
public:
    virtual ~Encoder() = default;
    virtual Codec codec() const = 0;
    virtual void configure(const EncodeSettings& s) = 0;
    // A packet with empty data means nothing changed. A new size starts with a key packet by itself.
    virtual std::optional<Packet> encode(const Frame& frame, bool key, std::string* err) = 0;
};

class UPDRAFT_DESK_EXPORT Decoder
{
public:
    virtual ~Decoder() = default;
    // The picture after this packet; null with a reason when it cannot be decoded (the caller asks for a key packet).
    virtual ImagePtr decode(const Packet& p, std::string* err) = 0;
};

class UPDRAFT_DESK_EXPORT Codecs
{
public:
    static constexpr int kMaxSide = 16384;
    // Best first; what this computer offers. On Linux video is for lighter sessions alone, and others stay as exact as they were.
    static std::vector<Codec> encoders(bool lighter = false);
    static std::vector<Codec> decoders();             // neither names KeptTiles
    static std::unique_ptr<Encoder> encoder(Codec c); // null when not offered
    static std::unique_ptr<Decoder> decoder(Codec c);

    static std::string name(Codec c)
    {
        return c == Codec::H264        ? "H.264"
               : c == Codec::RunTiles  ? "Simple tiles"
               : c == Codec::KeptTiles ? "Lighter tiles"
                                       : "Tiles";
    }

    static bool validSize(int w, int h)
    {
        return w > 0 && h > 0 && w <= kMaxSide && h <= kMaxSide && std::int64_t(w) * h <= 64'000'000;
    }

private:
#if defined(__APPLE__) || defined(_WIN32)
    static constexpr bool kVideoAlways = true;
#else
    static constexpr bool kVideoAlways = false;
#endif
    static std::unique_ptr<Encoder> platformEncoder(); // H.264 from the system, or null
    static std::unique_ptr<Decoder> platformDecoder();
};

// The NAL units of an Annex B stream (00 00 01 or 00 00 00 01 start codes), without their start codes.
class UPDRAFT_DESK_EXPORT AnnexB
{
public:
    static std::vector<std::string_view> units(std::string_view stream);

    static int type(std::string_view unit) { return unit.empty() ? 0 : static_cast<unsigned char>(unit[0]) & 0x1F; }

    static void append(std::string* stream, std::string_view unit);
};

} // namespace updraft::desk
