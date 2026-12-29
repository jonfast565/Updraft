// +--------------------------------------------------------------------------------------------------+
// | File:        Exports.h                                                                           |
// | Description: The class Exports                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../boot.h"
#include "Export.h"

#include <cstddef>

namespace updraft::win16
{

struct Exports
{
    const char* dll;
    const Export* first;
    std::size_t count;
};

extern const Exports kKernel;
extern const Exports kUser;
extern const Exports kGdi;
extern const Exports kCrt;
extern const Exports kVersion;
extern const Exports kDialogs;
extern const Exports kSockets;
extern const Exports kControls;

} // namespace updraft::win16
