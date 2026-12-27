// +--------------------------------------------------------------------------------------------------+
// | File:        HotSpot.h                                                                           |
// | Description: Which pixel of a pointer points, where the system does not say: guessed from how it |
// |              looks, and known once input put it somewhere.                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Image.h"

namespace updraft::desk
{

// Which pixel of a pointer points, where the system does not say: guessed from how it looks, and known once input put
// it somewhere.
class UPDRAFT_DESK_EXPORT HotSpot
{
public:
    void see(const Image& pointer); // another one than before
    bool put(int x, int y, int left,
             int top); // input pointed at x, y, and its picture came to be there. Whether that is news.

    int x() const { return m_x; }

    int y() const { return m_y; }

private:
    static int firstVisible(const std::uint8_t* row, int width); // width: none is

    int m_x = 0;
    int m_y = 0;
    int m_width = 0;
    int m_height = 0;
};

} // namespace updraft::desk
