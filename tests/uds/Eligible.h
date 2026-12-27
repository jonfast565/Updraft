// +--------------------------------------------------------------------------------------------------+
// | File:        Eligible.h                                                                          |
// | Description: Which programs can run here without reaching outside the sandbox or depending on    |
// |              this machine.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds/Instr.h"
#include "updraft/uds/Program.h"

#include <doctest/doctest.h>

#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

using namespace updraft;

// Which programs can run here without reaching outside the sandbox or depending on this machine.
class Eligible
{
public:
    static bool program(const uds::Program& p);

private:
    static bool code(const std::vector<uds::Instr>& instructions);
    static bool insideTexts(const std::vector<std::string>& texts);

    // Text that cannot name a place outside the sandbox: no absolute path, drive, home or parent folder.
    static bool insideText(const std::string& s);
};
