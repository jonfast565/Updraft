// +--------------------------------------------------------------------------------------------------+
// | File:        ImageSource.h                                                                       |
// | Description: A picture of the whole screen that the system makes, since Mac OS X 10.6.           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ScreenSource.h"

#include <ApplicationServices/ApplicationServices.h>

#include <vector>

namespace updraft::macosx
{

// A picture of the whole screen that the system makes, since Mac OS X 10.6. It is made when the first rows are asked
// for, and the others come from the same one. A screen with two pixels a point is made half as large.
class ImageSource : public ScreenSource
{
public:
    static bool there();

    bool size(int* width, int* height) override;
    bool rows(int from, int count, std::uint8_t* to) override;

private:
    bool take();

    std::vector<std::uint8_t> m_picture;
    int m_width = 0;
    int m_height = 0;
    int m_next = 0; // the row behind those that were read last
};

} // namespace updraft::macosx
