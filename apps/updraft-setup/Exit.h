// +--------------------------------------------------------------------------------------------------+
// | File:        Exit.h                                                                              |
// | Description: The exit codes of the setup program, from success to cancelled, no elevation and    |
// |              unmet requirements.                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#ifndef UPDRAFT_SETUP_CLI_ONLY
#include <QtQml/qqmlregistration.h>
#endif

enum Exit
{
    Ok = 0,
    Failed = 1,
    Cancelled = 2,
    Usage = 3,
    NoElevation = 4,
    ActivationFailed = 5,
    RequirementsNotMet = 6
};
