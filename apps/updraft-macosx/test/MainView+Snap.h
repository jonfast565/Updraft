// +--------------------------------------------------------------------------------------------------+
// | File:        MainView+Snap.h                                                                     |
// | Description: What belongs to MainView+Snap                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#import "../window/MainView.h"

#include <cstdio>
#include <cstdlib>

@interface MainView (Snap)
- (BOOL)lookFor:(NSString*)words;
- (void)pressReturn;
- (int)rowsShown;
@end
