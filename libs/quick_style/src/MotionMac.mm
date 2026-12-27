#include "updraft/quick_style/Motion.h"

#import <AppKit/AppKit.h>

namespace updraft::quick_style
{

bool Motion::reduced()
{
    return [[NSWorkspace sharedWorkspace] accessibilityDisplayShouldReduceMotion];
}

} // namespace updraft::quick_style
