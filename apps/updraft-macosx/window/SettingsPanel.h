// +--------------------------------------------------------------------------------------------------+
// | File:        SettingsPanel.h                                                                     |
// | Description: legacy::SettingsBook in Mac OS X's own controls: a list, and below it the check     |
// |              box, the pop-up menu or the line of the chosen setting.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ClientTask.h"
#include "updraft/legacy/SettingsBook.h"

#import <Cocoa/Cocoa.h>

#include <string>
#include <vector>

// legacy::SettingsBook in Mac OS X's own controls: a list, and below it the check box, the pop-up menu or the line of
// the chosen setting.
@interface SettingsPanel : NSObject
{
    updraft::legacy::SettingsBook* m_book;
    updraft::macosx::ClientTask* m_client;
    std::vector<updraft::legacy::SettingsBook::Line>* m_lines; // that the list shows
    NSString* m_given;                                         // the file with the changes, while the client has it
    NSTimer* m_timer;
    BOOL m_filling;   // the controls change because the program fills them
    NSPanel* m_panel; // the rest belongs to the views it is in
    NSPopUpButton* m_views;
    NSPopUpButton* m_choice;
    NSTextField* m_where;
    NSTextField* m_label;
    NSTextField* m_typed;
    NSTextField* m_said;
    NSSecureTextField* m_secret;
    NSTableView* m_table;
    NSButton* m_check;
    NSButton* m_do[updraft::legacy::SettingsBook::kMostButtons];
    NSButton* m_join;
    NSButton* m_discard;
    NSButton* m_yes;
    NSButton* m_close;
}
- (id)initWithFolder:(const std::string&)folder;
- (void)run; // until it is closed
- (NSPanel*)panel;
- (updraft::legacy::SettingsBook*)book;
- (BOOL)isSaving;
- (void)show;                          // everything that the book says
- (void)join:(const std::string&)file; // that was chosen, once the person said yes
@end
