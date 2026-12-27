// +--------------------------------------------------------------------------------------------------+
// | File:        GErrorHead.h                                                                        |
// | Description: The layout of GLib's error record, declared to read errors of the Secret Service    |
// |              without GLib's headers.                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <dlfcn.h>

namespace updraft::secret_store
{

struct GErrorHead
{
    unsigned domain;
    int code;
    char* message;
};

} // namespace updraft::secret_store
