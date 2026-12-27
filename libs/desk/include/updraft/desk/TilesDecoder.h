// +--------------------------------------------------------------------------------------------------+
// | File:        TilesDecoder.h                                                                      |
// | Description: Decodes the tile codec, which sends only the parts of a screen that changed.        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Decoder.h"
#include "updraft/desk/Packet.h"

#include <memory>

namespace updraft::desk
{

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
