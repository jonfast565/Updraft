#pragma once
#include "updraft/desk/Desktop.h"

namespace updraft::desk {

// Tells a sink about the pointer, and only what is new. For the backends that have it apart from the picture; one thread at a time.
class UPDRAFT_DESK_EXPORT PointerTeller {
public:
    explicit PointerTeller(Desktop::PointerSink sink = {}) : m_sink(std::move(sink)) {}
    explicit operator bool() const { return bool(m_sink); }
    // `x`, `y`: the pixel it points at, on a display of this size. `look`: null when it is the same as before.
    void tell(bool visible, int x, int y, int width, int height, std::shared_ptr<const Pointer::Look> look = nullptr);

private:
    Desktop::PointerSink m_sink;
    Pointer m_told;
    bool m_first = true;
};

// Which pixel of a pointer points, where the system does not say: guessed from how it looks, and known once input put it somewhere.
class UPDRAFT_DESK_EXPORT HotSpot {
public:
    void see(const Image &pointer);                          // another one than before
    bool put(int x, int y, int left, int top);               // input pointed at x, y, and its picture came to be there. Whether that is news.
    int x() const { return m_x; }
    int y() const { return m_y; }

private:
    int m_x = 0, m_y = 0, m_width = 0, m_height = 0;
};

} // namespace updraft::desk
