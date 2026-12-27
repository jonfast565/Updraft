// +--------------------------------------------------------------------------------------------------+
// | File:        Token.h                                                                             |
// | Description: A word of a script line as the Qt reference lexer finds it, with its column and     |
// |              quoting.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds/Token.h"

#include <cmath>
#include <QtCore>
#include <QString>

namespace reference
{

struct Token
{
    QString text;
    bool startsQuoted = false;
    int col = 1;
};

} // namespace reference
