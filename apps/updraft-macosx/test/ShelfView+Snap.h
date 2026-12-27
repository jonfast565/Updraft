// +--------------------------------------------------------------------------------------------------+
// | File:        ShelfView+Snap.h                                                                    |
// | Description: What belongs to ShelfView+Snap                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../window/ShelfView.h"

#include <cstdio>
#include <cstdlib>

@interface ShelfView (Snap)
- (void)type:(NSString*)letters;
- (void)lookFor:(NSString*)words;
- (void)choose:(int)choice of:(int)filter;
@end
