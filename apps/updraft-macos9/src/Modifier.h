// +--------------------------------------------------------------------------------------------------+
// | File:        Modifier.h                                                                          |
// | Description: On a classic Mac, a modifier key's key code and the event bit it stands for.        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <Events.h>
#include <LowMem.h>
#include <OSUtils.h>
#include <Resources.h>
#include <TextUtils.h>
#include <Timer.h>

namespace updraft::macos9
{

struct Modifier
{
    int key;
    int bit;
};

} // namespace updraft::macos9
