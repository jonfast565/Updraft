// +--------------------------------------------------------------------------------------------------+
// | File:        ShelfView.h                                                                         |
// | Description: The tab "Get Software": what narrows it down on top, then the packages as icons or  |
// |              as a list, and the chosen one below.                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Contents.h"

#import <Cocoa/Cocoa.h>

@class Controller;
@class PackageGrid;

// The tab "Get Software": what narrows it down on top, then the packages as icons or as a list, and the chosen one
// below.
@interface ShelfView : NSView
{
    Controller* m_controller;
    NSSearchField* m_search; // the views belong to this one
    NSPopUpButton* m_filters[updraft::legacy::Shelf::kFilters];
    NSSegmentedControl* m_way;
    PackageGrid* m_grid;
    NSTableView* m_list;
    NSBox* m_detail;
    NSTextField* m_text;
    NSButton* m_first;
    NSButton* m_remove;
    NSMutableDictionary* m_pictures; // by hash and category
    BOOL m_filling;
}
- (id)initWithFrame:(NSRect)frame controller:(Controller*)controller;
- (void)read;      // the controller has read what the client found
- (void)showState; // the chosen one, and which buttons rest
- (void)find;
- (void)showEverything;
- (void)setIcons:(BOOL)icons; // remembered for this user
- (void)sort:(int)column;
- (NSButton*)firstButton;
- (NSView*)packages; // the one of the two that shows
@end
