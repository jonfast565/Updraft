// +--------------------------------------------------------------------------------------------------+
// | File:        Walker.h                                                                            |
// | Description: Walks the tokens of a compliance rule to tell what is expected after the last one.  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "State.h"
#include "updraft/rule_lang/Token.h"

namespace updraft::fleet
{

class Walker
{
public:
    static bool isWord(const Token& t, const char* w) { return t.kind == Token::Word && t.text == w; }

    // Walks the tokens of the current rule and says what is expected after the last one.
    static State stateAfter(const std::vector<Token>& tokens);

    // The same for one condition on its own.
    static State inCondition(const std::vector<Token>& tokens);

private:
    // rule [id] [title] [for group [name]]: an id, title or group name is free text.
    static State header(const std::vector<Token>& tokens, size_t start);

    static void step(State& s, const Token& t);
};

} // namespace updraft::fleet
