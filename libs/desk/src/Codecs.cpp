#include "updraft/desk/Codecs.h"

#include "updraft/desk/Codec.h"
#include "updraft/desk/Decoder.h"
#include "updraft/desk/Encoder.h"
#include "updraft/desk/KeptTilesDecoder.h"
#include "updraft/desk/KeptTilesEncoder.h"
#include "updraft/desk/RunTiles.h"
#include "updraft/desk/RunTilesDecoder.h"
#include "updraft/desk/TilesDecoder.h"
#include "updraft/desk/TilesEncoder.h"
#ifdef UPDRAFT_DESK_VA
#include "linux/VaEncoder.h"
#endif

namespace updraft::desk
{

#if !defined(__APPLE__) && !defined(_WIN32)
#ifdef UPDRAFT_DESK_VA
std::unique_ptr<Encoder> Codecs::platformEncoder()
{
    return VaEncoder::make();
}

#else
std::unique_ptr<Encoder> Codecs::platformEncoder()
{
    return nullptr;
}

#endif
std::unique_ptr<Decoder> Codecs::platformDecoder()
{
    return nullptr;
}

#endif
std::unique_ptr<Encoder> Codecs::encoder(Codec c)
{
    if (c == Codec::Tiles)
    {
        return std::make_unique<TilesEncoder>();
    }

    if (c == Codec::KeptTiles)
    {
        return std::make_unique<KeptTilesEncoder>();
    }

    if (c == Codec::RunTiles)
    {
        return nullptr; // made by the old clients alone, with desk::RunTiles
    }

    return platformEncoder();
}

std::unique_ptr<Decoder> Codecs::decoder(Codec c)
{
    if (c == Codec::Tiles)
    {
        return std::make_unique<TilesDecoder>();
    }

    if (c == Codec::KeptTiles)
    {
        return std::make_unique<KeptTilesDecoder>();
    }

    if (c == Codec::RunTiles)
    {
        return std::make_unique<RunTilesDecoder>();
    }

    return platformDecoder();
}

std::vector<Codec> Codecs::encoders(bool lighter)
{
    if ((lighter || kVideoAlways) && platformEncoder())
    {
        return { Codec::H264, Codec::Tiles };
    }

    return { Codec::Tiles };
}

std::vector<Codec> Codecs::decoders()
{
    if (platformDecoder())
    {
        return { Codec::H264, Codec::Tiles, Codec::RunTiles };
    }

    return { Codec::Tiles, Codec::RunTiles };
}

} // namespace updraft::desk
