#include "updraft/desk/Codec.h"

#include "updraft/desk/KeptTiles.h"
#include "updraft/desk/RunTiles.h"
#include "updraft/desk/Tiles.h"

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

std::vector<std::string_view> AnnexB::units(std::string_view s)
{
    std::vector<std::string_view> out;

    static constexpr std::string_view kStart("\0\0\1", 3);
    std::size_t at = s.find(kStart);
    while (at != std::string_view::npos)
    {
        const std::size_t from = at + 3;
        at = s.find(kStart, from);
        std::string_view unit = s.substr(from, at == std::string_view::npos ? std::string_view::npos : at - from);

        while (!unit.empty() && unit.back() == '\0')
        {
            unit.remove_suffix(1); // a four-byte start code, or padding
        }

        if (!unit.empty())
        {
            out.push_back(unit);
        }
    }

    return out;
}

void AnnexB::append(std::string* stream, std::string_view unit)
{
    stream->append("\0\0\0\1", 4).append(unit);
}

} // namespace updraft::desk
