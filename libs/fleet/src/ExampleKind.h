// +--------------------------------------------------------------------------------------------------+
// | File:        ExampleKind.h                                                                       |
// | Description: The example files and command line of one kind of boot profile.                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

namespace updraft::fleet
{

struct ExampleKind
{
    const char* kind;
    const char* configName;
    const char* config;
    const char* kernel;
    const char* initrd;
    const char* iso;
    const char* cmdline;
};

} // namespace updraft::fleet
