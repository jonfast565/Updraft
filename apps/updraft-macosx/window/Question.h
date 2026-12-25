#pragma once
#include "updraft/lite/Contents.h"

#import <Cocoa/Cocoa.h>

// One question of lite::Contents: a line of text that is checked while it is typed, or a yes.
@interface Question : NSObject {
    updraft::lite::Contents::Action m_action;
    BOOL m_needed;
    NSPanel *m_panel;
    NSTextField *m_line, *m_problem;
    NSButton *m_yes;
}
// The answer ("" to a yes), or nil when it was cancelled.
+ (NSString *)ask:(const updraft::lite::Contents::Question &)question about:(updraft::lite::Contents::Action)action;
@end
