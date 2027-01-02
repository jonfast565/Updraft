// +--------------------------------------------------------------------------------------------------+
// | File:        ShareBanner.h                                                                       |
// | Description: Stays over everything while somebody sees this screen: who, the code, the time      |
// |              left, and a button that ends it.                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#import <Cocoa/Cocoa.h>

#include "updraft/legacy/Screen.h"

// Stays over everything while somebody sees this screen: who, the code, the time left, and a button that ends it. It
// can be pulled elsewhere.
@interface ShareBanner : NSObject
{
    NSPanel* m_panel;
    NSTextField* m_who;
    NSTextField* m_more;
    BOOL m_ended;
}
- (void)show:(const updraft::legacy::Screen::Banner&)banner;
- (void)hide;
- (BOOL)ended;
@end
