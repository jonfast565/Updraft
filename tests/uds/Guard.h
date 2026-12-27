// +--------------------------------------------------------------------------------------------------+
// | File:        Guard.h                                                                             |
// | Description: While one exists, installer file operations follow links as cautiously as when run  |
// |              by root.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds/Files.h"

#include <cstring>
#include <sys/stat.h>
#include <unistd.h>

class Guard
{
public:
    Guard() { updraft::uds::Files::guardForTests(true); }

    ~Guard() { updraft::uds::Files::guardForTests(false); }
};
