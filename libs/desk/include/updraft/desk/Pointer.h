// +--------------------------------------------------------------------------------------------------+
// | File:        Pointer.h                                                                           |
// | Description: The mouse pointer by itself, where a desktop tells of it apart from the screen      |
// |              (Desktop::pointerApart).                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Export.h"
#include "updraft/desk/Image.h"

#include <memory>

namespace updraft::desk
{

using ImagePtr = std::shared_ptr<const Image>;

// The mouse pointer by itself, where a desktop tells of it apart from the screen (Desktop::pointerApart).
struct Pointer
{
    struct Look
    {
        ImagePtr image; // its alpha counts, and the colours are multiplied by it
                        // the pixel that points
        int hotX = 0;
        int hotY = 0;
    };

    bool visible = false;
    // what it points at: 0..1 of the display that is captured
    double x = 0;
    double y = 0;
    std::shared_ptr<const Look> look; // null: as before
};

} // namespace updraft::desk
