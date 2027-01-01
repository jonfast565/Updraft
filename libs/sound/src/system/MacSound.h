// +--------------------------------------------------------------------------------------------------+
// | File:        MacSound.h                                                                          |
// | Description: A Mac: CoreAudio, what it plays through ScreenCaptureKit, and its question before   |
// |              anybody hears a microphone.                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "MacTap.h"
#include "MiniDevices.h"

#include <AVFoundation/AVFoundation.h>

namespace updraft::sound
{

// A Mac: CoreAudio, what it plays through ScreenCaptureKit, and its question before anybody hears a microphone.
class MacSound final : public MiniDevices
{
public:
    std::string problem(SoundKind kind) override
    {
        const AVAuthorizationStatus may = [AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeAudio];
        const bool refused = may == AVAuthorizationStatusDenied || may == AVAuthorizationStatusRestricted;

        return kind == SoundKind::Listen && refused ? "mic-permission" : MiniDevices::problem(kind);
    }

    // macOS asks a person here, once; until they answer a microphone would only give silence.
    std::unique_ptr<SoundStream> take(SoundKind kind, const std::string& device, int channels, Take to,
                                      std::string* why) override;

protected:
    std::unique_ptr<SoundStream> tap(const std::string&, int channels, Take to, std::string* why) override
    {
        return MacTap::open(channels, std::move(to), why); // all there is, whatever plays it
    }

private:
    static bool asks();
};

} // namespace updraft::sound
