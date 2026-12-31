#include "updraft/rule_lang/RuleCompletion.h"

#include "Expect.h"
#include "State.h"
#include "updraft/base/Text.h"
#include "updraft/rule_lang/Completion.h"
#include "updraft/rule_lang/FieldDef.h"
#include "updraft/rule_lang/FieldType.h"
#include "updraft/rule_lang/ObjectDef.h"
#include "updraft/rule_lang/RuleLanguage.h"
#include "updraft/rule_lang/RuleSchema.h"
#include "updraft/rule_lang/Token.h"
#include "updraft/rule_lang/Unit.h"
#include "Walker.h"

#include <algorithm>

namespace updraft::fleet
{

using base::Text;

namespace
{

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

}

// A word being typed: ASCII letters and digits, . _ -, and any non-ASCII character that is not a space.
bool RuleCompletion::wordUnit(char16_t c)
{
    if (c >= 0x80)
    {
        return c != 0xA0 && c != 0x3000 && !(c >= 0x2000 && c <= 0x200A) && c != 0x2028 && c != 0x2029;
    }

    return (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z') || (c >= u'0' && c <= u'9') || c == u'.' || c == u'_' ||
           c == u'-' || c == u'+';
}

bool RuleCompletion::startsWithIgnoringCase(std::string_view s, std::string_view prefix)
{
    return s.size() >= prefix.size() && Text::lower(s.substr(0, prefix.size())) == Text::lower(prefix);
}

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
    Completion completion;
    const std::u16string text = Text::toUtf16(before);
    size_t i = text.size();

    while (i > 0 && wordUnit(text[i - 1]))
    {
        --i;
    }

    const std::string prefix = Text::fromUtf16(std::u16string_view(text).substr(i));

    if (std::count(text.begin(), text.end(), u'"') % 2 == 1)
    {
        return completion; // inside a string
    }

    std::vector<Token> tokens = RuleLanguage::tokenize(Text::fromUtf16(std::u16string_view(text).substr(0, i)));

    const auto hasKind = [](const Token& t)
    {
        return t.kind == Token::Comment;
    };

    tokens.erase(std::remove_if(tokens.begin(), tokens.end(), hasKind), tokens.end());

    const State state = conditionOnly ? Walker::inCondition(tokens) : Walker::stateAfter(tokens);

    // Operators are symbols: they are only offered at the start of one, not while typing a word.
    for (const std::string& item : candidates(state, prefix))
    {
        if (startsWithIgnoringCase(item, prefix) && item != prefix)
        {
            completion.items.push_back(item);
        }
    }

    if (conditionOnly)
    {
        std::erase(completion.items, "rule");
    }

    completion.prefixLength = int(text.size() - i);
    return completion;
}

} // namespace updraft::fleet
