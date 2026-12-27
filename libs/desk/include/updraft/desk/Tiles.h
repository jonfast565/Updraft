#pragma once
#include "updraft/desk/Codec.h"

#include <memory>
#include <vector>

namespace updraft::desk
{

// Lossless: the 64x64 blocks that changed, compressed together with zstd. Data is a list of tile numbers and a zstd
// frame with their pixels, three bytes each, one colour plane difference-coded per row.
class UPDRAFT_DESK_EXPORT TilesEncoder final : public Encoder
{
public:
    static constexpr int kTile = 64;
    TilesEncoder();
    ~TilesEncoder() override;

    Codec codec() const override { return Codec::Tiles; }

    void configure(const EncodeSettings&) override {}

    std::optional<Packet> encode(const Frame& frame, bool key, std::string* err) override;

private:
    struct State;
    std::unique_ptr<State> d;
};

class UPDRAFT_DESK_EXPORT TilesDecoder final : public Decoder
{
public:
    TilesDecoder();
    ~TilesDecoder() override;
    ImagePtr decode(const Packet& p, std::string* err) override;

private:
    struct State;
    std::unique_ptr<State> d;
};

} // namespace updraft::desk
