// +--------------------------------------------------------------------------------------------------+
// | File:        Tok.h                                                                               |
// | Description: A token of the compliance rule language: its kind, place and text.                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/rule_lang/Token.h"

#include <cassert>
#include <cmath>
#include <cstring>
#include <string>

using namespace updraft::fleet;

struct Tok
{
    Token::Kind kind;
    int offset;
    int length;
    std::string text;
};
