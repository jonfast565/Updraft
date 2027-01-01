// +--------------------------------------------------------------------------------------------------+
// | File:        MainView.h                                                                          |
// | Description: What is in the window: Mac OS X's own controls, filled from the controller's        |
// |              legacy::Contents.                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Contents.h"

#import <Cocoa/Cocoa.h>

#ifndef NSINTEGER_DEFINED // came with 10.5
typedef int NSInteger;
typedef unsigned int NSUInteger;
#endif
#ifndef CGFLOAT_DEFINED
typedef float CGFloat;
#endif

@class Controller;
@class ShelfView;

// What is in the window: Mac OS X's own controls, filled from the controller's legacy::Contents. On top the logo, the
// name and when it last checked; then the tabs; at the bottom the status and the buttons.
@interface MainView : NSView
{
    Controller* m_controller;                                  // owns this view, and does what the buttons ask
    NSTabView* m_tabs;                                         // the rest belongs to the views it is in
    NSTableView* m_tables[updraft::legacy::Contents::kTabs];   // none for the software
    NSSearchField* m_search[updraft::legacy::Contents::kTabs]; // of the updates and the history; the shelf has its own
    ShelfView* m_shelf;

    // the second: of the tabs with a button of their own
    NSBox* m_detail;
    NSBox* m_abouts[updraft::legacy::Contents::kTabs];
    NSImageView* m_marks[updraft::legacy::Contents::kTabs];
    NSTextField* m_saids[updraft::legacy::Contents::kTabs];
    NSButton* m_acts[updraft::legacy::Contents::kTabs];
    NSImageView* m_icon;
    NSTextField* m_text;
    NSTextField* m_status;
    NSTextField* m_place;
    NSTextView* m_notes;
    NSProgressIndicator* m_progress;
    NSProgressIndicator* m_all;
    NSButton* m_install;
    NSButton* m_check;
    NSButton* m_update;
    std::vector<updraft::legacy::Contents::Row>* m_rows; // one list for each tab
}
+ (NSString*)string:(const std::string&)text; // MacRoman, as updraft-client writes it
+ (std::string)bytes:(NSString*)text;         // and back; what MacRoman does not have becomes something like it
- (id)initWithController:(Controller*)controller;
- (void)showAll;                                      // after the controller has read what the client found
- (void)showLive:(updraft::legacy::Contents::Tab)tab; // the list and what is said about the chosen one
- (void)showProgress;
- (BOOL)isOpen:(updraft::legacy::Contents::Tab)tab;
- (void)showState; // the status, the progress bar and which buttons rest
- (NSTabView*)tabs;
- (ShelfView*)shelf;
- (BOOL)find;               // to the search of the open tab; NO: it has none of its own here
- (int)historyRow;          // the chosen entry of the open history, or -1
- (NSView*)firstControl;    // the list has the keyboard first
- (NSButton*)defaultButton; // of the tab that is open
@end
