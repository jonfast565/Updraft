// +--------------------------------------------------------------------------------------------------+
// | File:        Question.h                                                                          |
// | Description: One question of legacy::Contents: a line of text that is checked while it is typed, |
// |              or a yes.                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Contents.h"

#import <Cocoa/Cocoa.h>

// One question of legacy::Contents: a line of text that is checked while it is typed, or a yes.
@interface Question : NSObject
{
    updraft::legacy::Contents::Action m_action;
    BOOL m_needed;
    NSPanel* m_panel;
    NSTextField* m_line;
    NSTextField* m_problem;
    NSButton* m_yes;
}
// The answer ("" to a yes), or nil when it was cancelled.
+ (NSString*)ask:(const updraft::legacy::Contents::Question&)question about:(updraft::legacy::Contents::Action)action;
@end
