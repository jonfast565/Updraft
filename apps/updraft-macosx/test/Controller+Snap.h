// +--------------------------------------------------------------------------------------------------+
// | File:        Controller+Snap.h                                                                   |
// | Description: What belongs to Controller+Snap                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../window/Controller.h"
#include "../window/MainView.h"

#include <cstdio>
#include <cstdlib>

@interface Controller (Snap)
- (MainView*)view;
- (void)endNow;
@end
