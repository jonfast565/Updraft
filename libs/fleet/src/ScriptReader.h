// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptReader.h                                                                      |
// | Description: The "script" object of a run-script command.                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet/Command.h"
#include "updraft/fleet/Script.h"
#include "updraft/fleet/ScriptCheck.h"

#include <cctype>

namespace updraft::fleet
{

// The "script" object of a run-script command. Every part is checked; one bad part rejects the whole command.
class ScriptReader
{
public:
    static bool refuse(std::string* why, const std::string& msg)
    {
        if (why)
        {
            *why = msg;
        }

        return false;
    }

public:
    static bool read(const base::Json& o, Command* c, std::string* why);

    static bool sealed(const base::Json& s, std::string* out,
                       std::string* why); // nothing in clear beside it: some would read it and others not

    static bool parts(const base::Json& s, Script* out, std::string* why);

    static bool absolutePath(std::string_view p);

private:
    static bool interpreter(const base::Json& s, Script* out, std::string* why);

    static bool body(const base::Json& s, Script* out, std::string* why);

    static bool args(const base::Json& v, std::vector<std::string>* out, const char* what, std::string* why);

    static bool timeout(const base::Json& s, Script* out, std::string* why);

    static bool checks(const base::Json& s, Script* out, std::string* why);

    static bool check(const base::Json& e, ScriptCheck* k, std::string* why);

    static bool checkValue(const ScriptCheck& k);
};

} // namespace updraft::fleet
