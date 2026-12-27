// +--------------------------------------------------------------------------------------------------+
// | File:        Grammar.h                                                                           |
// | Description: The VS Code grammar for .uds, generated from the op table so it never falls behind  |
// |              the language.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"

#include <cstdio>
#include <cstdlib>

using namespace updraft;

// The VS Code grammar for .uds, generated from the op table so it never falls behind the language.
class Grammar
{
public:
    static std::string vscode();

private:
    // A regular expression matching `s` literally: every character but letters, digits and '_' gets a backslash.
    static std::string escape(std::string_view s);

    static base::Json rule(const std::string& name, const std::string& match)
    {
        return base::Json().set("name", name).set("match", match);
    }

    static base::Json include(const std::string& what) { return base::Json().set("include", what); }

    static base::Json quoted(const std::string& name, const std::string& q)
    {
        return base::Json()
            .set("name", name)
            .set("begin", q)
            .set("end", q)
            .set("patterns", base::Json::Array{ include("#inside") });
    }

    static base::Json patterns(const std::string& keywords, const std::string& ops);

    static base::Json repository();
};
