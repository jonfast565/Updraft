// +--------------------------------------------------------------------------------------------------+
// | File:        MacTapOutput.h                                                                      |
// | Description: The class UpdraftTapOutput                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/sound/SoundDevices.h"

#include <ScreenCaptureKit/ScreenCaptureKit.h>

// Hands over what the Mac plays. Detached before its stream stops, so nothing late arrives.
API_AVAILABLE(macos(13.0))
@interface UpdraftTapOutput : NSObject <SCStreamOutput>
- (instancetype)initWithTake:(updraft::sound::SoundDevices::Take)take channels:(int)channels;
- (void)detach;
@end
