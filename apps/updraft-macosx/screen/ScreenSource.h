// +--------------------------------------------------------------------------------------------------+
// | File:        ScreenSource.h                                                                      |
// | Description: Where the picture of the main screen comes from: each generation of Mac OS X has    |
// |              its own way.                                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdint>
#include <memory>

namespace updraft::macosx
{

// Where the picture of the main screen comes from: each generation of Mac OS X has its own way.
class ScreenSource
{
public:
    virtual ~ScreenSource() = default;
    virtual bool size(int* width, int* height) = 0; // false: there is none that can be read
    // Rows of four bytes a pixel, X R G B, without the pointer.
    virtual bool rows(int from, int count, std::uint8_t* to) = 0;

    static std::unique_ptr<ScreenSource> here();
};

} // namespace updraft::macosx
