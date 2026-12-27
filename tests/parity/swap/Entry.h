// +--------------------------------------------------------------------------------------------------+
// | File:        Entry.h                                                                             |
// | Description: The install-log JSON as the Qt code wrote and read it (core/JournalTypes.h before   |
// |              the std port).                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <QProcess>
#include <QCryptographicHash>
#include <cstring>
#include <cerrno>
#include <cstdlib>
#include <cstdio>
#include <doctest/doctest.h>
#include <cmath>
#include <QtCore>
#include <QString>

namespace reference
{

// The install-log JSON as the Qt code wrote and read it (core/JournalTypes.h before the std port).
struct Entry
{
    QString kind;
    QString target;
    QString meta;
    QString section;
};

} // namespace reference
