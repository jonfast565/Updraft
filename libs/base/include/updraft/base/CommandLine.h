// +--------------------------------------------------------------------------------------------------+
// | File:        CommandLine.h                                                                       |
// | Description: Options for the Qt-free executables: "--name value", "--name=value", "-x value" or  |
// |              "-xvalue" (an alias), flags without a value, --help / -h, and "--" before arguments |
// |              that start with '-'.                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Export.h"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::base
{

// Options for the Qt-free executables: "--name value", "--name=value", "-x value" or "-xvalue" (an alias), flags
// without a value, --help / -h, and "--" before arguments that start with '-'. Like every parser here it refuses the
// whole command line with a reason: an unknown option, a missing value, a value given to a flag, an option given twice
// (unless it is repeatable), or more or fewer positional arguments than allowed (none by default).
class UPDRAFT_BASE_EXPORT CommandLine
{
public:
    struct Option
    {
        std::string name;      // without the leading "--"
        std::string valueName; // "" = a flag
        std::string help;
        std::string defaultValue;
        std::vector<std::string> aliases = {}; // one-letter names, used as "-x"
        bool repeatable = false;               // values() collects every occurrence
    };

    CommandLine(std::string program, std::string description);
    CommandLine& add(Option o);
    // Allows min..max positional arguments, shown in the help as `syntax` (e.g. "FILE.upkg [OUT]").
    CommandLine& positionals(std::size_t min, std::size_t max, std::string syntax);
    CommandLine& sayVersion();                                       // a program, not a command of one: takes --version
    bool parse(int argc, const char* const* argv, std::string* err); // argv[0] is the program
    bool parse(const std::vector<std::string>& args, std::string* err); // without the program

    bool helpRequested() const { return m_help; }

    bool versionRequested() const { return m_version; }

    bool answered() const; // printed the help or the version, which is all that was asked for
    std::string helpText() const;
    bool isSet(std::string_view name) const;
    std::string value(std::string_view name) const;               // the last given value, else the default
    std::vector<std::string> values(std::string_view name) const; // every given value, in order
    void set(const std::string& name,
             const std::vector<std::string>&
                 values); // after parse(): what the program worked out, in place of what was given

    const std::vector<std::string>& positional() const { return m_positional; }

    // Asks on the terminal; only "y" or "yes" is one. Nothing to read from is a no.
    static bool confirmed(const std::string& question);

private:
    const Option* find(std::string_view name) const;
    const Option* findAlias(std::string_view alias) const;
    bool takeLong(std::string_view arg, std::size_t* i, const std::vector<std::string>& args, std::string* err);
    bool takeShort(std::string_view arg, std::size_t* i, const std::vector<std::string>& args, std::string* err);
    bool give(const Option& o, const std::string& shown, std::string value, std::string* err);

    std::string m_program;
    std::string m_description;
    std::string m_syntax;
    std::vector<Option> m_options;
    std::vector<std::pair<std::string, std::string>> m_given;
    std::vector<std::string> m_positional;
    std::size_t m_minPos = 0;
    std::size_t m_maxPos = 0;
    bool m_help = false;
    bool m_version = false;
    bool m_saysVersion = false;
};

} // namespace updraft::base
