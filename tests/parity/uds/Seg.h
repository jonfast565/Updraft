// +--------------------------------------------------------------------------------------------------+
// | File:        Seg.h                                                                               |
// | Description: One step of a path into JSON, a key or an index, in the Qt reference.               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cmath>
#include <cstring>
#include <QtCore>
#include <QString>

namespace reference
{

struct Seg
{
    QString key;
    int index = -1;

    bool isIndex() const { return index >= 0; }
};

} // namespace reference
