// +--------------------------------------------------------------------------------------------------+
// | File:        Question.h                                                                          |
// | Description: One question of legacy::Contents: a line of text that is checked while it is typed, |
// |              or a yes.                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Platinum.h"
#include "updraft/base/Time.h"
#include "updraft/legacy/Contents.h"
#include "updraft/legacy/Host.h"
#include "updraft/legacy/Screen.h"

#include <functional>
#include <string>

namespace updraft::macos9
{

// One question of legacy::Contents: a line of text that is checked while it is typed, or a yes.
class Question
{
public:
    using Action = legacy::Contents::Action;
    using Clock = std::function<base::TimePoint()>;
    static bool ask(Action action, const legacy::Contents::Question& question, const Clock& now, std::string* answer);
    // Somebody wants to do something here: "Deny" is what Return and Escape do, and what no answer means.
    static legacy::Screen::Answer allow(const std::string& what, const legacy::Screen::Question& question);
    static bool tell(const std::string& title, const std::string& text, int seconds,
                     short kind = platinum::kNoteAlert); // true: a person closed it
    // `yes`: what a second button does, "" = there is none.
    static legacy::Host::Heard hear(const std::string& title, const std::string& text, const std::string& yes,
                                    int seconds, short kind = platinum::kNoteAlert);

private:
    static bool confirm(const legacy::Contents::Question& question);
};

} // namespace updraft::macos9
