// +--------------------------------------------------------------------------------------------------+
// | File:        RpmType.h                                                                           |
// | Description: The enum RpmType                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

namespace updraft::nativepkg
{

enum RpmType
{
    kInt16 = 3,
    kInt32 = 4,
    kString = 6,
    kBin = 7,
    kStringArray = 8,
    kI18n = 9
};

} // namespace updraft::nativepkg

using namespace updraft;
