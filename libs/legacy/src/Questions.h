// +--------------------------------------------------------------------------------------------------+
// | File:        Questions.h                                                                         |
// | Description: What the windows ask before they do something, and why an answer can't be used.     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Contents.h"

#include <optional>
#include <string>

namespace updraft::legacy
{

// What the windows ask before they do something, and why an answer can't be used.
class Questions
{
public:
    using Action = Contents::Action;
    using Question = Contents::Question;

    static Question end(const Running& running); // the chosen program
    static Question help(int subject);
    static Question package(Action action, const View::Package& package); // Remove or Ask
    static std::optional<Question> product(Action action, const View::Software& software, base::TimePoint now);
    static std::string problem(Action action, const std::string& answer, base::TimePoint now, bool needed);
};

} // namespace updraft::legacy
