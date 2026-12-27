// +--------------------------------------------------------------------------------------------------+
// | File:        Image.h                                                                             |
// | Description: Pixels in BGRA, 8 bits each, rows from the top.                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Export.h"

#include <cstdint>

namespace updraft::desk
{

// Pixels in BGRA, 8 bits each, rows from the top. `native` is the platform's own surface when there is one (a
// CVPixelBuffer on macOS), so an encoder on the same platform need not read the pixels.
class UPDRAFT_DESK_EXPORT Image
{
public:
    virtual ~Image() = default;
    virtual int width() const = 0;
    virtual int height() const = 0;
    virtual int stride() const = 0;                 // bytes from one row to the next
    virtual const std::uint8_t* pixels() const = 0; // valid while the image lives

    virtual void* native() const { return nullptr; }
};

} // namespace updraft::desk
