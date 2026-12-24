#pragma once
#include "updraft/base/Time.h"
#include "updraft/lite/Contents.h"

#include <functional>
#include <string>

namespace updraft::macos9 {

// One question of lite::Contents: a line of text that is checked while it is typed, or a yes.
class Question {
public:
    using Action = lite::Contents::Action;
    using Clock = std::function<base::TimePoint()>;
    static bool ask(Action action, const lite::Contents::Question &question, const Clock &now, std::string *answer);

private:
    static bool confirm(const lite::Contents::Question &question);
};

} // namespace updraft::macos9
