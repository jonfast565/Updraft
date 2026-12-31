#include "Walker.h"

#include "Expect.h"
#include "State.h"
#include "updraft/rule_lang/FieldType.h"
#include "updraft/rule_lang/RuleSchema.h"
#include "updraft/rule_lang/Token.h"
#include "updraft/rule_lang/Unit.h"

#include <algorithm>

namespace updraft::fleet
{

State Walker::stateAfter(const std::vector<Token>& tokens)
{
    State state;

    if (tokens.empty())
    {
        state.header = { "rule" };
        return state;
    }

    size_t start = 0; // the last "rule" word starts the current rule

    for (size_t i = tokens.size(); i-- > 0;)
    {
        if (isWord(tokens[i], "rule"))
        {
            start = i;
            break;
        }
    }

    const auto hasKind = [](const Token& t)
    {
        return t.kind == Token::Colon;
    };

    const auto colon = std::find_if(tokens.begin() + long(start), tokens.end(), hasKind);

    if (colon == tokens.end())
    {
        return header(tokens, start);
    }

    state.expect = Expect::Operand;

    for (auto it = colon + 1; it != tokens.end(); ++it)
    {
        step(state, *it);
    }

    return state;
}

State Walker::inCondition(const std::vector<Token>& tokens)
{
    State state;
    state.expect = Expect::Operand;

    for (const Token& t : tokens)
    {
        step(state, t);
    }

    return state;
}

State Walker::header(const std::vector<Token>& tokens, size_t start)
{
    State state;
    const size_t n = tokens.size() - start;
    bool hasFor = false;
    bool hasGroup = false;

    for (size_t i = start; i < tokens.size(); ++i)
    {
        hasFor = hasFor || isWord(tokens[i], "for");
        hasGroup = hasGroup || isWord(tokens[i], "group");
    }

    if (n >= 2 && !hasFor)
    {
        state.header = { "for" };
    }
    else if (hasFor && !hasGroup)
    {
        state.header = { "group" };
    }

    return state;
}

void Walker::step(State& s, const Token& t)
{
    switch (s.expect)
    {
    case Expect::Operand:
        if (isWord(t, "not") || t.kind == Token::LParen)
        {
            break;
        }

        if (t.kind != Token::Word)
        {
            break;
        }

        if (const auto resolved = RuleSchema::resolve(t.text))
        {
            s.field = resolved->field;
            s.expect = Expect::Operator;
        }

        break;
    case Expect::Operator:
        if (isWord(t, "exists") || isWord(t, "missing"))
        {
            s.expect = Expect::Next;
        }
        else if (t.kind == Token::Op || isWord(t, "contains") || isWord(t, "startswith"))
        {
            s.expect = Expect::Value;
        }

        break;
    case Expect::Value:
        s.expect = t.kind == Token::Number && (s.field->type == FieldType::Size || s.field->type == FieldType::Duration)
                       ? Expect::Unit
                       : Expect::Next;
        break;
    case Expect::Unit:
        s.expect = Expect::Next;
        break;
    case Expect::Next:
        if (isWord(t, "and") || isWord(t, "or"))
        {
            s.expect = Expect::Operand;
        }

        break; // ")" keeps Next
    case Expect::Header:
        break;
    }
}

} // namespace updraft::fleet
