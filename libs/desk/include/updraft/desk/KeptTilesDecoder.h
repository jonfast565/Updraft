// +--------------------------------------------------------------------------------------------------+
// | File:        KeptTilesDecoder.h                                                                  |
// | Description: Decodes the lighter tile codec, which also moves parts of the picture it already    |
// |              has.                                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Decoder.h"
#include "updraft/desk/Packet.h"
#include "updraft/desk/Picture.h"
#include "updraft/desk/Rect.h"

#include <memory>

namespace updraft::desk
{

class UPDRAFT_DESK_EXPORT KeptTilesDecoder final : public Decoder
{
public:
    KeptTilesDecoder();
    ~KeptTilesDecoder() override;
    ImagePtr decode(const Packet& p, std::string* err) override;

private:
    struct State;

    static void copyMoved(const Picture& from, const Rect& t, int dx, int dy, Picture* to);

    std::unique_ptr<State> d;
};

} // namespace updraft::desk
