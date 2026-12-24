#pragma once
#include "ClientTask.h"
#include "updraft/lite/Contents.h"

#import <Cocoa/Cocoa.h>

@class MainView;

// The one window, and updraft-client doing the work.
@interface Controller : NSObject {
    updraft::lite::Contents *m_contents;
    updraft::macosx::ClientTask *m_client;
    NSWindow *m_window;
    MainView *m_view;
    NSTimer *m_timer;
}
- (id)initWithFolder:(NSString *)folder;
- (updraft::lite::Contents *)contents;
- (void)about:(id)sender;
- (void)check:(id)sender;
- (void)updateAll:(id)sender;
- (void)pause:(id)sender;       // or resumes
- (void)perform:(id)sender;     // the action in the menu item's tag, about the selected product
- (void)filter:(id)sender;      // the history, by the menu item's tag
- (void)copy:(id)sender;        // the chosen entry of the history
- (void)install:(id)sender;
@end
