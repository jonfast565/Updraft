#import "MacTapOutput.h"

#include <algorithm>
#include <mutex>
#include <vector>

@implementation UpdraftTapOutput
{
    std::mutex _lock;
    updraft::sound::SoundDevices::Take _take;
    int _channels;
}

- (instancetype)initWithTake:(updraft::sound::SoundDevices::Take)take channels:(int)channels
{
    if ((self = [super init]))
    {
        _take = std::move(take);
        _channels = channels;
    }

    return self;
}

- (void)detach
{
    const std::lock_guard lock(_lock);

    _take = {};
}

// It comes as floats, each channel in a buffer of its own or all in one.
- (void)stream:(SCStream*)stream didOutputSampleBuffer:(CMSampleBufferRef)sample ofType:(SCStreamOutputType)type
{
    if (type != SCStreamOutputTypeAudio || !CMSampleBufferIsValid(sample))
    {
        return;
    }

    struct
    {
        AudioBufferList list;
        AudioBuffer more[7];
    } buffers;

    CMBlockBufferRef held = nullptr;

    const OSStatus got = CMSampleBufferGetAudioBufferListWithRetainedBlockBuffer(
        sample, nullptr, &buffers.list, sizeof buffers, nullptr, nullptr,
        kCMSampleBufferFlag_AudioBufferList_Assure16ByteAlignment, &held);
    if (got != noErr)
    {
        return;
    }

    const std::size_t frames = std::size_t(CMSampleBufferGetNumSamples(sample));
    std::vector<std::int16_t> out(frames * std::size_t(_channels));

    for (int c = 0; c < _channels; ++c)
    {
        const bool apart = buffers.list.mNumberBuffers > 1;
        const UInt32 which = apart ? std::min<UInt32>(UInt32(c), buffers.list.mNumberBuffers - 1) : 0;
        const AudioBuffer& from = buffers.list.mBuffers[which];
        const std::size_t step = std::max<std::size_t>(1, from.mNumberChannels);
        const std::size_t first = std::min<std::size_t>(apart ? 0 : std::size_t(c), step - 1);
        const auto* samples = static_cast<const float*>(from.mData);
        const std::size_t there = std::min(frames, from.mDataByteSize / sizeof(float) / step);
        for (std::size_t i = 0; i < there; ++i)
        {
            out[i * std::size_t(_channels) + std::size_t(c)] =
                std::int16_t(std::clamp(samples[i * step + first], -1.0f, 1.0f) * 32767);
        }
    }

    CFRelease(held);

    const std::lock_guard lock(_lock);

    if (_take)
    {
        _take(out.data(), frames);
    }
}

@end
