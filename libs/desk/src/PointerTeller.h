// +--------------------------------------------------------------------------------------------------+
// | File:        PointerTeller.h                                                                     |
// | Description: Tells a sink about the pointer, and only what is new.                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Desktop.h"

namespace updraft::desk
{

// Tells a sink about the pointer, and only what is new. For the backends that have it apart from the picture; one
// thread at a time.
class UPDRAFT_DESK_EXPORT PointerTeller
{
public:
    explicit PointerTeller(Desktop::PointerSink sink = {})
        : m_sink(std::move(sink))
    {}

    explicit operator bool() const { return bool(m_sink); }

    // `x`, `y`: the pixel it points at, on a display of this size. `look`: null when it is the same as before.
    void tell(bool visible, int x, int y, int width, int height, std::shared_ptr<const Pointer::Look> look = nullptr);

private:
    Desktop::PointerSink m_sink;
    Pointer m_told;
    bool m_first = true;
};

} // namespace updraft::desk
