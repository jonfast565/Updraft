// +--------------------------------------------------------------------------------------------------+
// | File:        Codecs.h                                                                            |
// | Description: The video and tile codecs this computer can encode and decode, best first.          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Codec.h"
#include "updraft/desk/Decoder.h"
#include "updraft/desk/Encoder.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace updraft::desk
{

class UPDRAFT_DESK_EXPORT Codecs
{
public:
    static constexpr int kMaxSide = 16384;
    // Best first; what this computer offers. On Linux video is for lighter sessions alone, and others stay as exact as
    // they were.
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

} // namespace updraft::desk
