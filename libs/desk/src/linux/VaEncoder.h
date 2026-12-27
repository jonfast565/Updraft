// +--------------------------------------------------------------------------------------------------+
// | File:        VaEncoder.h                                                                         |
// | Description: H.264 by the graphics card (VA-API).                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Encoder.h"

#include <memory>

namespace updraft::desk
{

// H.264 by the graphics card (VA-API). Its library and driver are looked for when they are needed: null without them,
// or when the card can't.
class VaEncoder
{
public:
    static std::unique_ptr<Encoder> make();
};

} // namespace updraft::desk
