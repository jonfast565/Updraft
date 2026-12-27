#include "UpdraftStreamOutput.h"

#include "PixelBufferImage.h"
#include "updraft/desk/Desktop.h"

#include <mutex>
#include <AppKit/AppKit.h>
#include <ApplicationServices/ApplicationServices.h>
#include <IOKit/pwr_mgt/IOPMLib.h>
#include <ScreenCaptureKit/ScreenCaptureKit.h>

using updraft::desk::Clock;
using updraft::desk::Desktop;
@implementation UpdraftStreamOutput
{
    std::mutex _lock;
    Desktop::FrameSink _sink;
    std::function<void()> _stopped;
}

- (instancetype)initWithSink:(Desktop::FrameSink)sink stopped:(std::function<void()>)stopped
{
    if ((self = [super init]))
    {
        _sink = std::move(sink);
        _stopped = std::move(stopped);
    }

    return self;
}

- (void)detach
{
    const std::lock_guard lock(_lock);
    _sink = {};
    _stopped = {};
}

- (void)stream:(SCStream*)stream didOutputSampleBuffer:(CMSampleBufferRef)sample ofType:(SCStreamOutputType)type
{
    if (type != SCStreamOutputTypeScreen || !CMSampleBufferIsValid(sample))
    {
        return;
    }

    NSArray* attachments = (__bridge NSArray*)CMSampleBufferGetSampleAttachmentsArray(sample, false);
    NSNumber* status = attachments.firstObject[SCStreamFrameInfoStatus];
    CVPixelBufferRef buffer = CMSampleBufferGetImageBuffer(sample);

    if (status.integerValue != SCFrameStatusComplete || !buffer)
    {
        return; // idle: nothing on the screen changed
    }

    updraft::desk::Frame frame;
    frame.image = std::make_shared<updraft::desk::PixelBufferImage>(buffer);
    frame.captured = Clock::now();
    const std::lock_guard lock(_lock);

    if (_sink)
    {
        _sink(std::move(frame));
    }
}

- (void)stream:(SCStream*)stream didStopWithError:(NSError*)error
{
    const std::lock_guard lock(_lock);

    if (_stopped)
    {
        _stopped();
    }
}

@end
