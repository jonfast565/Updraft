// +--------------------------------------------------------------------------------------------------+
// | File:        ShelfView+Private.h                                                                 |
// | Description: What belongs to ShelfView+Private                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../window/ShelfView.h"

#include <cstdio>
#include <cstdlib>

@interface ShelfView (Private)
- (void)seek:(id)sender;
- (void)filter:(id)sender;
@end
