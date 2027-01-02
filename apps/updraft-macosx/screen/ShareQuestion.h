// +--------------------------------------------------------------------------------------------------+
// | File:        ShareQuestion.h                                                                     |
// | Description: Asks whoever sits at this Mac whether somebody may see its screen.                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#import <Cocoa/Cocoa.h>

#include "updraft/legacy/Screen.h"

// Asks whoever sits at this Mac whether somebody may see its screen. Return and Escape deny, and so does the clock.
@interface ShareQuestion : NSObject
{
    NSPanel* m_panel;
    NSTextField* m_left;
    NSTimer* m_timer;
    int m_seconds;
}
+ (updraft::legacy::Screen::Answer)ask:(const updraft::legacy::Screen::Question&)question;
@end
