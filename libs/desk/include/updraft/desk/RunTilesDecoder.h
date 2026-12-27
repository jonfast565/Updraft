// +--------------------------------------------------------------------------------------------------+
// | File:        RunTilesDecoder.h                                                                   |
// | Description: Decodes the simple tile codec into the picture it keeps.                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Decoder.h"
#include "updraft/desk/Packet.h"
#include "updraft/desk/Picture.h"
#include "updraft/desk/Rect.h"

#include <memory>
#include <string>

namespace updraft::desk
{

class UPDRAFT_DESK_EXPORT RunTilesDecoder final : public Decoder
{
public:
    RunTilesDecoder();
    ~RunTilesDecoder() override;
    ImagePtr decode(const Packet& p, std::string* err) override;

private:
    static void draw(Picture& to, const Rect& r, const std::uint32_t* from);

    std::shared_ptr<Picture> m_picture;
};

} // namespace updraft::desk
