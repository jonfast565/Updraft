// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptUnit.h                                                                        |
// | Description: A script while it is compiled: what for, what is known of it so far, and what is    |
// |              wrong with it.                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../ScriptText.h"
#include "updraft/uds/Diagnostic.h"
#include "updraft/uds/PreprocessResult.h"
#include "updraft/uds/Program.h"

#include <set>
#include <string>
#include <vector>

namespace updraft::uds
{

// A script while it is compiled: what for, what is known of it so far, and what is wrong with it. Its readers share it.
class ScriptUnit
{
public:
    // A function that may only read and compare, and who names it.
    struct ValidatorUse
    {
        std::string func;
        std::string page;
        int file;
        int line;
        int col;
    };

    ScriptUnit(std::string os, std::string payload, PreprocessResult source)
        : targetOs(std::move(os)),
          payloadDir(std::move(payload)),
          pp(std::move(source))
    {}

    ScriptUnit(const ScriptUnit&) = delete;
    ScriptUnit& operator=(const ScriptUnit&) = delete;

    Diagnostic make(int file, int line, int col, Diagnostic::Severity sev, const std::string& msg) const
    {
        return pp.make(file, line, col, sev, msg);
    }

    void addVar(const std::string& u)
    {
        if (vars.insert(u).second)
        {
            prog.vars.push_back(u);
        }
    }

    const std::string targetOs;
    const std::string payloadDir;
    PreprocessResult pp;
    Program prog;
    std::vector<Diagnostic> diags;
    std::set<std::string> vars;           // prog.vars, for lookups
    std::vector<ValidatorUse> validators; // checked at the end: the function bodies must exist by then
    // $APPDIR needs a runtime that knows it, so any script that mentions it is format 3 (an older setup refuses it up
    // front)
    bool usesAppDir = false;
    bool stop = false; // too much to go on
};

} // namespace updraft::uds
