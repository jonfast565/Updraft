#pragma once
#include "updraft/quick_style/Export.h"

namespace updraft::quick_style {

// Whether the person asked the system for less movement on screen.
class UPDRAFT_QUICK_STYLE_EXPORT Motion {
public:
    static bool reduced();
};

} // namespace updraft::quick_style
