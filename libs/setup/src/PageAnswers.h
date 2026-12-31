// +--------------------------------------------------------------------------------------------------+
// | File:        PageAnswers.h                                                                       |
// | Description: The answers to a script's own pages: those that were given, checked, and the        |
// |              defaults for the rest.                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/setup/SetupOptions.h"
#include "updraft/uds/Program.h"

#include <functional>
#include <map>
#include <string>

namespace updraft::setup
{

// The answers to a script's own pages: those that were given, checked, and the defaults for the rest. They are kept in
// the options, as the variables of the run.
class PageAnswers
{
public:
    using Check = std::function<bool(const uds::PageIR& page, std::string* why)>; // the page's own function

    PageAnswers(const uds::Program& program, SetupOptions& options)
        : m_program(program),
          m_options(options)
    {}

    bool fill(const Check& check, std::string* err);
    std::map<std::string, std::string> preset() const; // for the interpreter

private:
    static bool refuse(std::string* err, const std::string& why); // always false
    const uds::PageIR* customPage(const std::string& id) const;
    bool apply(const PageAnswer& answer, std::string* err);
    bool fillFields(const uds::PageIR& page, std::string* err);

    const uds::Program& m_program;
    SetupOptions& m_options;
    bool m_applied = false; // those of the command line
};

} // namespace updraft::setup
