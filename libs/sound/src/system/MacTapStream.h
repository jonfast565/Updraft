// +--------------------------------------------------------------------------------------------------+
// | File:        MacTapStream.h                                                                      |
// | Description: The class MacTapStream                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "MacTapOutput.h"

namespace updraft::sound
{

class API_AVAILABLE(macos(13.0)) MacTapStream final : public SoundStream
{
public:
    ~MacTapStream() override
    {
        [m_output detach];
        [m_stream stopCaptureWithCompletionHandler:nil];
    }

    std::string start(int channels, SoundDevices::Take to);

private:
    static dispatch_time_t soon() { return dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC); }

    static SCDisplay* anyDisplay();

    SCStream* m_stream = nil;

    UpdraftTapOutput* m_output = nil;
};

} // namespace updraft::sound
