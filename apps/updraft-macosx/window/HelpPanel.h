// +--------------------------------------------------------------------------------------------------+
// | File:        HelpPanel.h                                                                         |
// | Description: The help: its topics in a list, and beside it the chosen one.                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/HelpText.h"

#import <Cocoa/Cocoa.h>

#include <vector>

// The help: its topics in a list, and beside it the chosen one. It stays open beside the main window.
@interface HelpPanel : NSObject
{
    std::vector<updraft::legacy::HelpText::Topic>* m_topics;
    NSPanel* m_panel;
    NSTableView* m_table; // these belong to the views they are in
    NSTextView* m_text;
}
- (void)open:(int)topic;
- (void)choose:(int)topic;
- (NSPanel*)panel;
@end
