// +--------------------------------------------------------------------------------------------------+
// | File:        Controller+Snap.h                                                                   |
// | Description: What belongs to Controller+Snap                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#import "../window/Controller.h"
#import "../window/MainView.h"

#include <cstdio>
#include <cstdlib>

@interface Controller (Snap)
- (MainView*)view;
- (void)endNow;
@end
