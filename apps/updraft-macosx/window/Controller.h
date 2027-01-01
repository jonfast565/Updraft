// +--------------------------------------------------------------------------------------------------+
// | File:        Controller.h                                                                        |
// | Description: The one window, and updraft-client doing the work.                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ClientTask.h"
#include "MacPrograms.h"
#include "updraft/legacy/Contents.h"

#import <Cocoa/Cocoa.h>

@class HelpPanel;
@class MainView;

// The one window, and updraft-client doing the work.
@interface Controller : NSObject
{
    updraft::legacy::Contents* m_contents;
    updraft::macosx::ClientTask* m_client;
    updraft::macosx::ClientTask* m_stopper; // beside the one that works
    std::string* m_folder;
    NSWindow* m_window;
    MainView* m_view;
    HelpPanel* m_help; // once it was opened
    updraft::macosx::MacPrograms* m_programs;

    // the second: while the programs are open
    NSTimer* m_timer;
    NSTimer* m_looks;
}
- (id)initWithFolder:(NSString*)folder;
- (updraft::legacy::Contents*)contents;
- (std::string)file:(const std::string&)name; // of the client's folder
- (void)about:(id)sender;
- (void)settings:(id)sender;
- (void)help:(id)sender; // about the open page
- (void)check:(id)sender;
- (void)updateAll:(id)sender;
- (void)pause:(id)sender;   // or resumes
- (void)perform:(id)sender; // the action in the menu item's tag, about the selected product
- (void)filter:(id)sender;  // the history, by the menu item's tag
- (void)copy:(id)sender;    // the chosen entry of the history
- (void)install:(id)sender;
- (void)get:(id)sender;           // the chosen software, or asks for it
- (void)look;                     // at what runs now
- (void)end:(id)sender;           // the chosen program
- (void)stopFiles:(id)sender;     // the chosen operation
- (void)chooseSubject:(id)sender; // of a request for help: a menu at the button
- (void)askForHelp:(id)sender;    // about the subject in the menu item's tag
+ (void)addSubjects:(NSMenu*)menu to:(id)target;
- (void)find:(id)sender; // in the open tab; This Computer has nothing to find, so it looks for software
- (void)showEverything:(id)sender;
- (void)view:(id)sender; // the software as icons (tag 0) or as a list
- (void)sort:(id)sender; // by the column in the menu item's tag
@end
