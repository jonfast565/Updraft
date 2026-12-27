// +--------------------------------------------------------------------------------------------------+
// | File:        PackageGrid.h                                                                       |
// | Description: Software as icons: a picture, its name and how it stands, as many beside each other |
// |              as fit.                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#import <Cocoa/Cocoa.h>

// Software as icons: a picture, its name and how it stands, as many beside each other as fit. The arrows, Home, End and
// the start of a name choose one. Its action is sent when another one is chosen.
@interface PackageGrid : NSMatrix
{
    int m_count;
    id m_finder; // is asked rowStarting: (an NSString) for what is typed
    NSMutableString* m_typed;
    NSTimeInterval m_typedAt;
}
- (id)initWithWidth:(float)width finder:(id)finder;
- (void)setCount:(int)count;
- (void)setImage:(NSImage*)image name:(NSString*)name state:(NSString*)state shown:(BOOL)shown at:(int)index;
- (void)choose:(int)index; // -1: none
- (int)chosen;
@end

@interface NSObject (PackageFinder)
- (int)rowStarting:(NSString*)text;
@end
