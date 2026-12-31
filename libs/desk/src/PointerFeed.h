// +--------------------------------------------------------------------------------------------------+
// | File:        PointerFeed.h                                                                       |
// | Description: The pointer apart from the picture.                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Frame.h"
#include "updraft/desk/Messages.h"
#include "updraft/desk/Pointer.h"

#include <memory>
#include <optional>

namespace updraft::desk
{

// The pointer apart from the picture. The viewer draws it where its own hand is, so it is told of a place only when
// that is another. Every call needs the session's lock.
class PointerFeed
{
public:
    // What the viewer is to be told now.
    struct News
    {
        std::shared_ptr<const Pointer::Look> look;
        std::optional<Messages::PointerAt> at;
    };

    void begin() { *this = {}; } // another display is shown

    void setApart(bool on) { m_apart = on; }

    bool apart() const { return m_apart; } // the desktop tells of it

    void pointed(Pointer p);          // by the desktop
    void steered(double x, double y); // the viewer put it there
    Clock::time_point due() const;    // max() = there is nothing to tell
    // mayTell: the screen may be shown and the network takes it. Else it is asked again a little later.
    News take(Clock::time_point now, bool mayTell);

private:
    bool m_apart = false;
    bool m_moved = false; // since the viewer was told
    Pointer m_now;
    Pointer m_told;
    std::shared_ptr<const Pointer::Look> m_look; // not sent yet
    Clock::time_point m_next{};
    Clock::time_point m_steered{};
};

} // namespace updraft::desk
