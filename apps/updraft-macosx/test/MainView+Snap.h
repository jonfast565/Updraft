// +--------------------------------------------------------------------------------------------------+
// | File:        MainView+Snap.h                                                                     |
// | Description: What belongs to MainView+Snap                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../window/MainView.h"

#include <cstdio>
#include <cstdlib>

@interface MainView (Snap)
- (BOOL)lookFor:(NSString*)words;
- (void)pressReturn;
- (int)rowsShown;
@end
