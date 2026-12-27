// +--------------------------------------------------------------------------------------------------+
// | File:        Activation.h                                                                        |
// | Description: One machine that has activated a license key: the product, its version, the         |
// |              platform and when.                                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"

#include <optional>
#include <string>

struct Activation
{
    std::string machine;
    std::string product;
    std::string version;
    std::string platform;
    std::optional<updraft::base::TimePoint> when; // absent when a stored one could not be read
};
