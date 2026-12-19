#pragma once
#include "updraft/base/Export.h"

#include <string>
#include <string_view>
#include <vector>

namespace updraft::base {

// Long options for the Qt-free executables: "--name value" or "--name=value", flags without a value, --help / -h.
// Like every parser here it refuses the whole command line with a reason: an unknown option, a missing value, a value
// given to a flag, an option given twice, or a stray argument.
class UPDRAFT_BASE_EXPORT CommandLine {
public:
    struct Option {
        std::string name;            // without the leading "--"
        std::string valueName;       // "" = a flag
        std::string help;
        std::string defaultValue;
    };

    CommandLine(std::string program, std::string description);
    CommandLine &add(Option o);
    bool parse(int argc, const char *const *argv, std::string *err);

    bool helpRequested() const { return m_help; }
    std::string helpText() const;
    bool isSet(std::string_view name) const;
    std::string value(std::string_view name) const;   // the given value, else the default

private:
    const Option *find(std::string_view name) const;
    bool take(std::string_view arg, int *i, int argc, const char *const *argv, std::string *err);

    std::string m_program, m_description;
    std::vector<Option> m_options;
    std::vector<std::pair<std::string, std::string>> m_given;
    bool m_help = false;
};

} // namespace updraft::base
