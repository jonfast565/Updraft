#include "updraft/fleet/RuleCompletion.h"

#include "updraft/base/Text.h"
#include "updraft/fleet/RuleLanguage.h"
#include "updraft/fleet/RuleSchema.h"

#include <algorithm>

namespace updraft::fleet
{

using base::Text;

namespace
{

enum class Expect
{
    Header,
    Operand,
    Operator,
    Value,
    Unit,
    Next
};

struct State
{
    Expect expect = Expect::Header;
    const FieldDef* field = nullptr; // the field a pending operator/value/unit belongs to
    std::vector<std::string> header; // what the rule header allows next
};

class Walker
{
public:
    static bool isWord(const Token& t, const char* w) { return t.kind == Token::Word && t.text == w; }

    // Walks the tokens of the current rule and says what is expected after the last one.
    static State stateAfter(const std::vector<Token>& tokens)
    {
        State s;

        if (tokens.empty())
        {
            s.header = { "rule" };
            return s;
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

        const auto colon = std::find_if(tokens.begin() + long(start), tokens.end(),
                                        [](const Token& t)
                                        {
                                            return t.kind == Token::Colon;
                                        });

        if (colon == tokens.end())
        {
            return header(tokens, start);
        }

        s.expect = Expect::Operand;

        for (auto it = colon + 1; it != tokens.end(); ++it)
        {
            step(s, *it);
        }

        return s;
    }

    // The same for one condition on its own.
    static State inCondition(const std::vector<Token>& tokens)
    {
        State s;
        s.expect = Expect::Operand;

        for (const Token& t : tokens)
        {
            step(s, t);
        }

        return s;
    }

private:
    // rule [id] [title] [for group [name]]: an id, title or group name is free text.
    static State header(const std::vector<Token>& tokens, size_t start)
    {
        State s;
        const size_t n = tokens.size() - start;
        bool hasFor = false, hasGroup = false;

        for (size_t i = start; i < tokens.size(); ++i)
        {
            hasFor = hasFor || isWord(tokens[i], "for");
            hasGroup = hasGroup || isWord(tokens[i], "group");
        }

        if (n >= 2 && !hasFor)
        {
            s.header = { "for" };
        }
        else if (hasFor && !hasGroup)
        {
            s.header = { "group" };
        }

        return s;
    }

    static void step(State& s, const Token& t)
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

            if (const auto f = RuleSchema::resolve(t.text))
            {
                s.field = f->field;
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
            s.expect =
                t.kind == Token::Number && (s.field->type == FieldType::Size || s.field->type == FieldType::Duration)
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
};

std::vector<std::string> paths(const std::string& prefix)
{
    std::vector<std::string> out;

    const std::vector<std::string> parts = Text::split(prefix, '.');
    for (const ObjectDef& o : RuleSchema::objects())
    {
        if (parts.size() == 1)
        {
            out.push_back(o.name + ".");
            continue;
        }

        if (o.name != parts[0])
        {
            continue;
        }

        if (o.keyed && parts.size() == 2)
        {
            continue; // the name is free text
        }

        const std::string stem =
            o.keyed ? o.name + "." + Text::join(std::vector<std::string>(parts.begin() + 1, parts.end() - 1), ".") + "."
                    : o.name + ".";
        for (const FieldDef& f : o.fields)
        {
            out.push_back(stem + f.name);
        }
    }

    return out;
}

// A word being typed: ASCII letters and digits, . _ -, and any non-ASCII character that is not a space.
bool wordUnit(char16_t c)
{
    if (c >= 0x80)
    {
        return c != 0xA0 && c != 0x3000 && !(c >= 0x2000 && c <= 0x200A) && c != 0x2028 && c != 0x2029;
    }

    return (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z') || (c >= u'0' && c <= u'9') || c == u'.' || c == u'_' ||
           c == u'-' || c == u'+';
}

bool startsWithIgnoringCase(std::string_view s, std::string_view prefix)
{
    return s.size() >= prefix.size() && Text::lower(s.substr(0, prefix.size())) == Text::lower(prefix);
}

std::vector<std::string> candidates(const State& s, const std::string& prefix)
{
    std::vector<std::string> all;

    switch (s.expect)
    {
    case Expect::Header:
        return s.header;
    case Expect::Operand:
        all = paths(prefix);

        if (prefix.empty() || std::string_view("not").substr(0, prefix.size()) == prefix)
        {
            all.push_back("not");
        }

        return all;
    case Expect::Operator:
        all = RuleSchema::operatorsFor(s.field->type);
        all.insert(all.end(), { "exists", "missing" });
        return all;
    case Expect::Value:
        if (s.field->type == FieldType::Bool)
        {
            return { "true", "false" };
        }

        for (const std::string& c : s.field->choices)
        {
            all.push_back('"' + c + '"');
        }

        return all;
    case Expect::Unit:
        for (const Unit& u : s.field->type == FieldType::Size ? RuleSchema::sizeUnits() : RuleSchema::durationUnits())
        {
            all.push_back(u.name);
        }

        return all;
    case Expect::Next:
        return { "and", "or", "rule" };
    }

    return all;
}

} // namespace

Completion RuleCompletion::at(std::string_view before)
{
    return complete(before, false);
}

Completion RuleCompletion::inCondition(std::string_view before)
{
    return complete(before, true);
}

Completion RuleCompletion::complete(std::string_view before, bool conditionOnly)
{
    Completion c;
    const std::u16string text = Text::toUtf16(before);
    size_t i = text.size();

    while (i > 0 && wordUnit(text[i - 1]))
    {
        --i;
    }

    const std::string prefix = Text::fromUtf16(std::u16string_view(text).substr(i));

    if (std::count(text.begin(), text.end(), u'"') % 2 == 1)
    {
        return c; // inside a string
    }

    std::vector<Token> tokens = RuleLanguage::tokenize(Text::fromUtf16(std::u16string_view(text).substr(0, i)));
    tokens.erase(std::remove_if(tokens.begin(), tokens.end(),
                                [](const Token& t)
                                {
                                    return t.kind == Token::Comment;
                                }),
                 tokens.end());

    const State s = conditionOnly ? Walker::inCondition(tokens) : Walker::stateAfter(tokens);
    // Operators are symbols: they are only offered at the start of one, not while typing a word.
    for (const std::string& item : candidates(s, prefix))
    {
        if (startsWithIgnoringCase(item, prefix) && item != prefix)
        {
            c.items.push_back(item);
        }
    }

    if (conditionOnly)
    {
        std::erase(c.items, "rule");
    }

    c.prefixLength = int(text.size() - i);
    return c;
}

} // namespace updraft::fleet
