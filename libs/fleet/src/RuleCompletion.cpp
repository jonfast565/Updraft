#include "updraft/fleet/RuleCompletion.h"
#include "updraft/fleet/RuleLanguage.h"
#include "updraft/fleet/RuleSchema.h"

#include <algorithm>

namespace updraft::fleet {

namespace {

enum class Expect { Header, Operand, Operator, Value, Unit, Next };

struct State {
    Expect expect = Expect::Header;
    std::optional<FieldType> field;   // the field a pending operator/value/unit belongs to
    QStringList header;               // what the rule header allows next
};

bool isWord(const Token &t, const char *w) { return t.kind == Token::Word && t.text == QLatin1String(w); }

// Walks the tokens of the current rule and says what is expected after the last one.
State stateAfter(const QList<Token> &tokens)
{
    State s;
    int start = 0;
    for (int i = 0; i < tokens.size(); ++i) if (isWord(tokens[i], "rule") && (i == 0 || s.expect == Expect::Next)) start = i;
    // a "rule" word after a finished condition starts a new rule; find the last one
    for (int i = tokens.size() - 1; i >= 0; --i) if (isWord(tokens[i], "rule")) { start = i; break; }
    if (tokens.isEmpty()) { s.header = {"rule"}; return s; }
    int colon = -1;
    for (int i = start; i < tokens.size(); ++i) if (tokens[i].kind == Token::Colon) { colon = i; break; }
    if (colon < 0) {
        const int n = int(tokens.size()) - start;   // rule [id] [title] [for group [name]]
        bool hasFor = false, hasGroup = false;
        for (int i = start; i < tokens.size(); ++i) { hasFor = hasFor || isWord(tokens[i], "for"); hasGroup = hasGroup || isWord(tokens[i], "group"); }
        if (n >= 2 && !hasFor) s.header = {"for"};
        else if (hasFor && !hasGroup) s.header = {"group"};
        return s;   // an id, title or group name is free text
    }
    s.expect = Expect::Operand;
    for (int i = colon + 1; i < tokens.size(); ++i) {
        const Token &t = tokens[i];
        switch (s.expect) {
        case Expect::Operand:
            if (isWord(t, "not") || t.kind == Token::LParen) break;
            if (t.kind == Token::Word && RuleSchema::resolve(t.text)) { s.field = RuleSchema::resolve(t.text)->field->type; s.expect = Expect::Operator; }
            break;
        case Expect::Operator:
            if (isWord(t, "exists") || isWord(t, "missing")) s.expect = Expect::Next;
            else if (t.kind == Token::Op || isWord(t, "contains") || isWord(t, "startswith")) s.expect = Expect::Value;
            break;
        case Expect::Value:
            if (t.kind == Token::Number && (*s.field == FieldType::Size || *s.field == FieldType::Duration)) s.expect = Expect::Unit;
            else s.expect = Expect::Next;
            break;
        case Expect::Unit: s.expect = Expect::Next; break;
        case Expect::Next:
            if (isWord(t, "and") || isWord(t, "or")) s.expect = Expect::Operand;
            break;   // ")" keeps Next
        case Expect::Header: break;
        }
    }
    return s;
}

QStringList paths(const QString &prefix)
{
    QStringList out;
    const QStringList parts = prefix.split(u'.');
    for (const ObjectDef &o : RuleSchema::objects()) {
        if (parts.size() == 1) { out << o.name + u'.'; continue; }
        if (o.name != parts[0]) continue;
        if (o.keyed && parts.size() == 2) continue;   // the name is free text
        const QString stem = o.keyed ? o.name + u'.' + parts[1] + u'.' : o.name + u'.';
        for (const FieldDef &f : o.fields) out << stem + f.name;
    }
    return out;
}

} // namespace

Completion RuleCompletion::at(const QString &before)
{
    Completion c;
    int i = before.size();
    while (i > 0 && (before[i - 1].isLetterOrNumber() || before[i - 1] == u'.' || before[i - 1] == u'_' || before[i - 1] == u'-')) --i;
    const QString prefix = before.mid(i);
    const bool inWord = !prefix.isEmpty();
    if (before.count(u'"') % 2 == 1) return c;   // inside a string
    QList<Token> tokens = RuleLanguage::tokenize(before.left(i));
    tokens.erase(std::remove_if(tokens.begin(), tokens.end(), [](const Token &t) { return t.kind == Token::Comment; }), tokens.end());
    if (!tokens.isEmpty() && tokens.last().kind == Token::Comment) return c;
    const State s = stateAfter(tokens);
    QStringList all;
    switch (s.expect) {
    case Expect::Header: all = s.header; break;
    case Expect::Operand: all = paths(prefix); if (prefix.isEmpty() || QStringLiteral("not").startsWith(prefix)) all << "not"; break;
    case Expect::Operator: all = RuleSchema::operatorsFor(*s.field) + QStringList{"exists", "missing"}; break;
    case Expect::Value: if (*s.field == FieldType::Bool) all = {"true", "false"}; break;
    case Expect::Unit: for (const Unit &u : *s.field == FieldType::Size ? RuleSchema::sizeUnits() : RuleSchema::durationUnits()) all << u.name; break;
    case Expect::Next: all = {"and", "or", "rule"}; break;
    }
    // Operators are symbols: they are only offered at the start of one, not while typing a word.
    for (const QString &item : all)
        if (item.startsWith(prefix, Qt::CaseInsensitive) && item != prefix && (inWord || prefix.isEmpty())) c.items << item;
    c.prefixLength = int(prefix.size());
    return c;
}

} // namespace updraft::fleet
