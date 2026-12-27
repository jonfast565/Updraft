// +--------------------------------------------------------------------------------------------------+
// | File:        EncodeSettings.h                                                                    |
// | Description: The bit rate and frames a second asked of a screen encoder.                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

namespace updraft::desk
{

struct EncodeSettings
{
    int bitrate = 12'000'000; // bits a second (H264)
    int fps = 60;
};

} // namespace updraft::desk
