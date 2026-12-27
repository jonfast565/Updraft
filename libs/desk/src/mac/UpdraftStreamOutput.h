// +--------------------------------------------------------------------------------------------------+
// | File:        UpdraftStreamOutput.h                                                               |
// | Description: Hands the stream's frames to a sink.                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Desktop.h"

#include <AppKit/AppKit.h>
#include <ApplicationServices/ApplicationServices.h>
#include <IOKit/pwr_mgt/IOPMLib.h>
#include <ScreenCaptureKit/ScreenCaptureKit.h>

// Hands the stream's frames to a sink. Detached before the stream stops, so a late frame goes nowhere.
@interface UpdraftStreamOutput : NSObject <SCStreamOutput, SCStreamDelegate>
- (instancetype)initWithSink:(updraft::desk::Desktop::FrameSink)sink stopped:(std::function<void()>)stopped;
- (void)detach;
@end
