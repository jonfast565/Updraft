// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptOption.h                                                                      |
// | Description: --script FILE [--interpreter NAME] [--arg A]...                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/CommandLine.h"
#include "updraft/fleet/Script.h"

#include <string>

// --script FILE [--interpreter NAME] [--arg A]... [--timeout-min N] [--check NAME:KIND:VALUE]...: the script of a push
// or of a staged rollout. Without --interpreter the first line or the extension decides, and stderr says which it was.
class ScriptOption
{
public:
    static bool read(const updraft::base::CommandLine& p, updraft::fleet::Script* s, std::string* why);
    static std::string interpreterHelp(const std::string& verb);
    static int languages(); // updraftctl fleet scripts languages: the table in docs/fleet-console.md

private:
    static bool interpreter(const updraft::base::CommandLine& p, updraft::fleet::Script* s, std::string* why);
};
