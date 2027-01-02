// +--------------------------------------------------------------------------------------------------+
// | File:        FramebufferSource.h                                                                 |
// | Description: The screen's own memory, as Mac OS X 10.4 and 10.5 let everybody in the session     |
// |              read it.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ScreenSource.h"

#include <ApplicationServices/ApplicationServices.h>

namespace updraft::macosx
{

// The screen's own memory, as Mac OS X 10.4 and 10.5 let everybody in the session read it. Thousands and millions of
// colours; 256 are left out.
class FramebufferSource : public ScreenSource
{
public:
    FramebufferSource();

    bool size(int* width, int* height) override;
    bool rows(int from, int count, std::uint8_t* to) override;

private:
    using Base = void*(CGDirectDisplayID);
    using Number = std::size_t(CGDirectDisplayID);

    Base* m_base;
    Number* m_stride;
    Number* m_depth;
};

} // namespace updraft::macosx
