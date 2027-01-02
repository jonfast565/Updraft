// +--------------------------------------------------------------------------------------------------+
// | File:        Pointer.h                                                                           |
// | Description: The mouse pointer, which no picture of the screen has in it.                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/PointerShape.h"

#include <cstdint>

namespace updraft::macosx
{

// The mouse pointer, which no picture of the screen has in it. Since Mac OS X 10.6 a program can ask how it looks;
// before, it is always the arrow.
class Pointer
{
public:
    void look(std::uint64_t now);                                        // where it is, and now and then how it looks
    void draw(std::uint8_t* rows, int width, int from, int count) const; // X R G B

private:
    bool take(); // the system's own picture

    static constexpr std::uint64_t kEvery = 150; // milliseconds

    desk::PointerShape m_shape;
    int m_hotX = 0;
    int m_hotY = 0;
    int m_x = 0;
    int m_y = 0;
    std::uint64_t m_looked = 0;
};

} // namespace updraft::macosx
