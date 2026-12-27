// +--------------------------------------------------------------------------------------------------+
// | File:        MainMenu.h                                                                          |
// | Description: On old Mac OS X, builds the client's menu bar.                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <Cocoa/Cocoa.h>

@interface MainMenu : NSObject
+ (void)build:(id)target;
@end
