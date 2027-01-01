#include "MacTapStream.h"

#import "MacTapOutput.h"
#include "updraft/sound/SoundFormat.h"

namespace updraft::sound
{

std::string MacTapStream::start(int channels, SoundDevices::Take to)
{
    SCDisplay* display = anyDisplay();

    if (!display)
    {
        return "no-permission";
    }

    SCStreamConfiguration* config = [[SCStreamConfiguration alloc] init];
    config.capturesAudio = YES;
    config.excludesCurrentProcessAudio = YES;
    config.sampleRate = SoundFormat::kRate;
    config.channelCount = channels;
    config.width = 2; // nobody looks at these pictures: they aren't even asked for
    config.height = 2;
    config.minimumFrameInterval = CMTimeMake(1, 1);

    SCContentFilter* filter = [[SCContentFilter alloc] initWithDisplay:display excludingWindows:@[]];

    m_output = [[UpdraftTapOutput alloc] initWithTake:std::move(to) channels:channels];
    m_stream = [[SCStream alloc] initWithFilter:filter configuration:config delegate:nil];

    NSError* error = nil;
    dispatch_queue_t queue = dispatch_queue_create("updraft.sound.tap", DISPATCH_QUEUE_SERIAL);
    if (![m_stream addStreamOutput:m_output type:SCStreamOutputTypeAudio sampleHandlerQueue:queue error:&error])
    {
        return "no-device";
    }

    dispatch_semaphore_t done = dispatch_semaphore_create(0);
    __block BOOL ok = NO;

    [m_stream startCaptureWithCompletionHandler:^(NSError* e) {
      ok = e == nil;
      dispatch_semaphore_signal(done);
    }];

    return dispatch_semaphore_wait(done, soon()) == 0 && ok ? "" : "no-permission";
}

SCDisplay* MacTapStream::anyDisplay()
{
    dispatch_semaphore_t done = dispatch_semaphore_create(0);
    __block SCDisplay* found = nil;

    [SCShareableContent getShareableContentWithCompletionHandler:^(SCShareableContent* content, NSError*) {
      found = content.displays.firstObject;
      dispatch_semaphore_signal(done);
    }];

    return dispatch_semaphore_wait(done, soon()) == 0 ? found : nil;
}

} // namespace updraft::sound
