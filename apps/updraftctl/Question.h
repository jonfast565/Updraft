// +--------------------------------------------------------------------------------------------------+
// | File:        Question.h                                                                          |
// | Description: What a person is asked before their key approves something that is only somebody    |
// |              else's word: a file that doesn't verify, or what the fleet server says.             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>

// What a person is asked before their key approves something that is only somebody else's word: a file that doesn't
// verify, or what the fleet server says. Without a person at a terminal the answer is no.
class Question
{
public:
    static bool yes(const std::string& question);
    // "" = `text`, which doesn't verify because of `bad`, was shown and may be approved as it is; `sure`: they looked
    // already.
    static std::string unverified(const std::string& what, const std::string& bad, const std::string& text, bool sure);
};
