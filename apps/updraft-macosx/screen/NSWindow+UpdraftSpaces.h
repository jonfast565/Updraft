// +--------------------------------------------------------------------------------------------------+
// | File:        NSWindow+UpdraftSpaces.h                                                            |
// | Description: What belongs to NSWindow+UpdraftSpaces                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#import <Cocoa/Cocoa.h>

// 10.4 has no Spaces, and its headers no name for this.
@interface NSWindow (UpdraftSpaces)
- (void)setCollectionBehavior:(NSUInteger)behavior;
@end
