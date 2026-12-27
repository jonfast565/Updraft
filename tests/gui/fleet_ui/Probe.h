// +--------------------------------------------------------------------------------------------------+
// | File:        Probe.h                                                                             |
// | Description: Prints the SHA-256 of its own file: the script's proof of which bytes ran.          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <QClipboard>
#include <QtQml/qqmlregistration.h>

// Prints the SHA-256 of its own file: the script's proof of which bytes ran.
struct Probe
{
    const char* id;
    const char* body;
};
