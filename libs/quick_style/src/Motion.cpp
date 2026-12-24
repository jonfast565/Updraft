#include "updraft/quick_style/Motion.h"

#ifdef _WIN32
#include <windows.h>
#endif

namespace updraft::quick_style {

bool Motion::reduced()
{
#ifdef _WIN32
    BOOL animate = TRUE;
    return SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animate, 0) && !animate;
#else
    return false;   // the desktops have no common setting
#endif
}

} // namespace updraft::quick_style
