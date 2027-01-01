#include "MacSound.h"

#include "MacTap.h"
#include "MiniDevices.h"

#include <AVFoundation/AVFoundation.h>

namespace updraft::sound
{

std::unique_ptr<SoundStream> MacSound::take(SoundKind kind, const std::string& device, int channels, Take to,
                                            std::string* why)
{
    if (kind == SoundKind::Listen && asks())
    {
        *why = "mic-asked";

        return nullptr;
    }

    return MiniDevices::take(kind, device, channels, std::move(to), why);
}

bool MacSound::asks()
{
    if ([AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeAudio] != AVAuthorizationStatusNotDetermined)
    {
        return false;
    }

    [AVCaptureDevice requestAccessForMediaType:AVMediaTypeAudio
                             completionHandler:^(BOOL){
                             }];
    return true;
}

std::unique_ptr<SoundDevices> SoundDevices::here()
{
    return std::make_unique<MacSound>();
}

} // namespace updraft::sound
