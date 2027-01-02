// +--------------------------------------------------------------------------------------------------+
// | File:        Panel.h                                                                             |
// | Description: What the helper's two small windows are put together from.                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#import <Cocoa/Cocoa.h>

#include <string>

// What the helper's two small windows are put together from.
@interface Panel : NSObject
+ (NSString*)string:(const std::string&)text;
+ (NSTextField*)label:(NSRect)frame in:(NSView*)view;
+ (NSButton*)button:(NSRect)frame title:(NSString*)title target:(id)target action:(SEL)action in:(NSView*)view;
@end
