// +--------------------------------------------------------------------------------------------------+
// | File:        MacPointer.h                                                                        |
// | Description: The pointer apart from the picture: macOS tells nobody when it moves, so it is      |
// |              looked at as often as a picture would come.                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../PointerTeller.h"

#include <ApplicationServices/ApplicationServices.h>

#include <atomic>
#include <thread>
#include "updraft/desk/Picture.h"

namespace updraft::desk
{

// The pointer apart from the picture: macOS tells nobody when it moves, so it is looked at as often as a picture would
// come.
class MacPointer
{
public:
    // `width`, `height`: of the display in the picture's pixels.
    MacPointer(CGDirectDisplayID display, int width, int height, Desktop::PointerSink sink);
    ~MacPointer();

private:
    void run();
    void look();
    std::shared_ptr<const Pointer::Look> shape(); // null: as before, or macOS doesn't say

    const CGDirectDisplayID m_display;
    const int m_width;
    const int m_height;
    PointerTeller m_teller;
    std::shared_ptr<Picture> m_image;
    int m_ticks = 0;
    std::atomic<bool> m_on{ true };
    std::thread m_thread;
};

} // namespace updraft::desk
