// +--------------------------------------------------------------------------------------------------+
// | File:        Probe.h                                                                             |
// | Description: Prints its own file as hexadecimal, then its arguments one per line in brackets.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

// Prints its own file as hexadecimal, then its arguments one per line in brackets.
struct Probe
{
    const char* id;
    const char* body;
};
