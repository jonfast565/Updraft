// +--------------------------------------------------------------------------------------------------+
// | File:        Step.h                                                                              |
// | Description: One level of picture quality: bit rate, scale and frames a second.                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cmath>

namespace updraft::desk
{

struct Step
{
    int bitrate;
    double scale;
    int fps;
};

} // namespace updraft::desk
