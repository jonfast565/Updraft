#include "updraft/fleet/RuleLanguage.h"

#include "updraft/base/Text.h"
#include "updraft/base/Version.h"
#include "updraft/fleet/PackageVersion.h"
#include "updraft/fleet/RuleSchema.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <set>

namespace updraft::fleet
{

using base::Json;
using base::Text;

namespace
{

// Character classes over UTF-16 units. Only ASCII letters and digits start words and numbers.
class Chars
{
public:
    static bool space(char16_t c) // Unicode White_Space
    {
        return (c >= 0x09 && c <= 0x0D) || c == 0x20 || c == 0x85 || c == 0xA0 || c == 0x1680 ||
               (c >= 0x2000 && c <= 0x200A) || c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x205F || c == 0x3000;
    }

    static bool digit(char16_t c) { return c >= u'0' && c <= u'9'; }

    static bool letter(char16_t c) { return (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z'); }

    static bool word(char16_t c) { return letter(c) || digit(c) || c == u'.' || c == u'_' || c == u'-' || c == u'+'; }

    static bool highSurrogate(char16_t c) { return c >= 0xD800 && c <= 0xDBFF; }
};

Diagnostic diagnosticAt(const std::u16string& text, int offset, int length, std::string message)
{
    Diagnostic d;
    d.offset = offset;
    d.length = std::max(1, length);
    d.message = std::move(message);
    const int upto = std::min<int>(offset, int(text.size()));
    const auto begin = text.begin(), end = text.begin() + upto;
    d.line = int(std::count(begin, end, u'\n')) + 1;
    const auto lastNewline = std::find(std::make_reverse_iterator(end), std::make_reverse_iterator(begin), u'\n');
    d.column = upto - int(lastNewline.base() - begin) + 1;
    return d;
}

// Whole-string name rules for ids and groups.
bool nameOk(std::string_view s, bool lowerOnly)
{
    if (s.empty() || s.size() > 40)
    {
        return false;
    }

    return std::all_of(s.begin(), s.end(),
                       [&](char c)
                       {
                           return (c >= 'a' && c <= 'z') || (!lowerOnly && c >= 'A' && c <= 'Z') ||
                                  (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
                       });
}

// ---- lexer -------------------------------------------------------------------------------------------------------

class Lexer
{
public:
    Lexer(const std::u16string& text, std::vector<Diagnostic>* errors)
        : m_text(text),
          m_errors(errors)
    {}

    std::vector<Token> run()
    {
        while (m_pos < size())
        {
            const char16_t c = m_text[m_pos];

            if (Chars::space(c))
            {
                ++m_pos;
                continue;
            }

            if (c == u'#')
            {
                comment();
            }
            else if (c == u'"')
            {
                string();
            }
            else if (Chars::digit(c))
            {
                numberOrVersion();
            }
            else if (Chars::letter(c))
            {
                word();
            }
            else
            {
                punctuation(c);
            }
        }

        return m_out;
    }

private:
    int size() const { return int(m_text.size()); }

    std::string slice(int start, int end) const
    {
        return Text::fromUtf16(std::u16string_view(m_text).substr(start, end - start));
    }

    void push(Token::Kind k, int start, int end, std::string text)
    {
        m_out.push_back({ k, start, end - start, std::move(text) });
    }

    void error(int start, int end, std::string msg)
    {
        push(Token::Error, start, end, slice(start, std::min(end, size())));

        if (m_errors)
        {
            m_errors->push_back(diagnosticAt(m_text, start, end - start, std::move(msg)));
        }
    }

    void comment()
    {
        const int start = m_pos;

        while (m_pos < size() && m_text[m_pos] != u'\n')
        {
            ++m_pos;
        }

        push(Token::Comment, start, m_pos, slice(start, m_pos));
    }

    void string()
    {
        const int start = m_pos++;
        std::u16string value;

        while (m_pos < size() && m_text[m_pos] != u'"' && m_text[m_pos] != u'\n')
        {
            if (m_text[m_pos] == u'\\')
            {
                if (m_pos + 1 >= size() || (m_text[m_pos + 1] != u'"' && m_text[m_pos + 1] != u'\\'))
                {
                    error(m_pos, m_pos + 2, "only \\\" and \\\\ can follow a backslash");
                    ++m_pos;
                    continue;
                }

                ++m_pos;
            }

            value += m_text[m_pos++];
        }

        if (m_pos >= size() || m_text[m_pos] != u'"')
        {
            error(start, m_pos, "this text is missing its closing quote");
            return;
        }

        ++m_pos;

        if (value.size() > 200)
        {
            error(start, m_pos, "text longer than 200 characters");
            return;
        }

        push(Token::String, start, m_pos, Text::fromUtf16(value));
    }

    void word()
    {
        const int start = m_pos;

        while (m_pos < size() && Chars::word(m_text[m_pos]))
        {
            ++m_pos;
        }

        push(Token::Word, start, m_pos, slice(start, m_pos));
    }

    // 10 -> Number, 10GB -> Number + Word, 1.2.0 / 1.2.0-beta.1 -> Version
    void numberOrVersion()
    {
        const int start = m_pos;

        while (m_pos < size() && Chars::word(m_text[m_pos]))
        {
            ++m_pos;
        }

        const std::string run = slice(start, m_pos);
        const int digits = leadingNumber(run);

        if (digits == int(run.size()))
        {
            push(Token::Number, start, m_pos, run);
            return;
        }

        const bool unitTail = digits > 0 && std::all_of(run.begin() + digits, run.end(),
                                                        [](char c)
                                                        {
                                                            return Chars::letter(char16_t(c));
                                                        });
        if (unitTail)
        {
            push(Token::Number, start, start + digits, run.substr(0, digits));
            push(Token::Word, start + digits, m_pos, run.substr(digits));
            return;
        }

        push(Token::Version, start, m_pos, run);
    }

    // Length of the leading \d+(\.\d+)? in `s` (0 if none). The run is ASCII.
    static int leadingNumber(std::string_view s)
    {
        size_t i = 0;

        while (i < s.size() && Chars::digit(char16_t(s[i])))
        {
            ++i;
        }

        if (i == 0)
        {
            return 0;
        }

        size_t j = i;
        if (j + 1 < s.size() && s[j] == '.' && Chars::digit(char16_t(s[j + 1])))
        {
            ++j;

            while (j < s.size() && Chars::digit(char16_t(s[j])))
            {
                ++j;
            }

            return int(j);
        }

        return int(i);
    }

    void punctuation(char16_t c)
    {
        const int start = m_pos++;

        const char16_t next = m_pos < size() ? m_text[m_pos] : u'\0';
        switch (c)
        {
        case u'(':
            push(Token::LParen, start, m_pos, "(");
            return;
        case u')':
            push(Token::RParen, start, m_pos, ")");
            return;
        case u':':
            push(Token::Colon, start, m_pos, ":");
            return;
        case u'<':
        case u'>':
            if (next == u'=')
            {
                ++m_pos;
            }

            push(Token::Op, start, m_pos, slice(start, m_pos));
            return;
        case u'=':
            if (next == u'=')
            {
                ++m_pos;
                push(Token::Op, start, m_pos, "==");
                return;
            }

            error(start, m_pos, "use == to compare");
            return;
        case u'!':
            if (next == u'=')
            {
                ++m_pos;
                push(Token::Op, start, m_pos, "!=");
                return;
            }

            error(start, m_pos, "use 'not' to negate, or != to compare");
            return;
        default:
            break;
        }

        if (Chars::highSurrogate(c) && m_pos < size())
        {
            ++m_pos; // one error for the whole character
        }

        error(start, m_pos, "unexpected character '" + slice(start, m_pos) + "'");
    }

    const std::u16string& m_text;
    std::vector<Diagnostic>* m_errors;
    int m_pos = 0;
    std::vector<Token> m_out;
};

// ---- parser ------------------------------------------------------------------------------------------------------

class Parser
{
public:
    Parser(const std::u16string& text, const std::vector<Token>& tokens, std::vector<Diagnostic>* errors)
        : m_text(text),
          m_errors(errors)
    {
        for (const Token& t : tokens)
        {
            if (t.kind != Token::Comment)
            {
                m_t.push_back(t);
            }
        }

        m_t.push_back({ Token::Error, int(text.size()), 0, {} }); // end marker: kind Error with length 0
    }

    std::vector<ComplianceRule> file()
    {
        std::vector<ComplianceRule> rules;

        while (!atEnd())
        {
            if (int(rules.size()) >= RuleLanguage::kMaxRules)
            {
                report(peek(), "more than " + std::to_string(RuleLanguage::kMaxRules) + " rules");
                break;
            }

            if (auto r = rule())
            {
                rules.push_back(std::move(*r));
            }
            else
            {
                resync();
            }
        }

        return rules;
    }

    using Node = std::optional<Json>;

    Node search()
    {
        const Token first = peek();
        auto node = orExpr(0);

        if (!node)
        {
            return std::nullopt;
        }

        if (!atEnd())
        {
            report(peek(), "expected 'and', 'or' or the end, found " + describe(peek()));
            return std::nullopt;
        }

        std::string why;
        int leaves = 0;
        if (!RuleParser::validExpr(*node, 1, &leaves, &why))
        {
            report(first, why);
            return std::nullopt;
        }

        return node;
    }

private:
    bool atEnd() const { return m_pos >= int(m_t.size()) - 1; }

    const Token& peek() const { return m_t[std::min<size_t>(m_pos, m_t.size() - 1)]; }

    static bool isWord(const Token& t, const char* w) { return t.kind == Token::Word && t.text == w; }

    bool atWord(const char* w) const { return isWord(peek(), w); }

    const Token& take()
    {
        const Token& t = peek();

        if (!atEnd())
        {
            ++m_pos;
        }

        return t;
    }

    // An Error token has been reported by the lexer already.
    void report(const Token& t, std::string msg)
    {
        if (t.kind == Token::Error && t.length > 0)
        {
            return;
        }

        m_errors->push_back(diagnosticAt(m_text, t.offset, t.length ? t.length : 1, std::move(msg)));
    }

    static std::string describe(const Token& t)
    {
        return t.length == 0 ? "the end" : "'" + (t.kind == Token::String ? "\"" + t.text + "\"" : t.text) + "'";
    }

    void resync()
    {
        while (!atEnd() && !atWord("rule"))
        {
            ++m_pos;
        }
    }

    std::optional<ComplianceRule> rule()
    {
        const Token head = take();
        if (!isWord(head, "rule"))
        {
            report(head, "expected 'rule', found " + describe(head));
            return std::nullopt;
        }

        const Token id = take();

        const bool idKind = id.kind == Token::Word || id.kind == Token::Number || id.kind == Token::Version;
        if (!idKind || !nameOk(id.text, true))
        {
            report(id, "a rule needs an id of 1-40 characters from a-z 0-9 . _ - ; found " + describe(id));
            return std::nullopt;
        }

        if (m_ids.count(id.text))
        {
            report(id, "there is already a rule '" + id.text + "'");
            return std::nullopt;
        }

        m_ids.insert(id.text);
        ComplianceRule r;
        r.id = id.text;
        r.title = id.text;

        if (peek().kind == Token::String)
        {
            const Token title = take();

            const size_t n = Text::utf16Length(title.text);
            if (n == 0 || n > 120)
            {
                report(title, "a title is 1-120 characters");
                return std::nullopt;
            }

            r.title = title.text;
        }

        if (atWord("for"))
        {
            take();

            if (!atWord("group"))
            {
                report(peek(), "expected 'group' after 'for', found " + describe(peek()));
                return std::nullopt;
            }

            take();
            const Token g = take();

            if (g.kind != Token::String || !nameOk(g.text, false))
            {
                report(g, "expected a group name in quotes (letters, digits . _ -), found " + describe(g));
                return std::nullopt;
            }

            r.hostGroup = g.text;
        }

        const Token colon = take();
        if (colon.kind != Token::Colon)
        {
            report(colon, "expected ':' before the condition, found " + describe(colon));
            return std::nullopt;
        }

        const auto node = orExpr(0);

        if (!node)
        {
            return std::nullopt;
        }

        if (!atEnd() && !atWord("rule"))
        {
            report(peek(), "expected 'and', 'or' or the next 'rule', found " + describe(peek()));
            return std::nullopt;
        }

        std::string why;
        int leaves = 0;
        if (!RuleParser::validExpr(*node, 1, &leaves, &why))
        {
            report(id, why);
            return std::nullopt;
        }

        if (node->contains("fact"))
        {
            static_cast<Condition&>(r) = *RuleParser::conditionFromJson(*node);
        }
        else
        {
            r.expr = *node;
        }

        return r;
    }

    static Node group(const char* key, std::vector<Json> kids)
    {
        if (kids.size() == 1)
        {
            return std::move(kids.front());
        }

        Json o;
        o.set(key, Json(Json::Array(std::move(kids))));
        return o;
    }

    Node orExpr(int depth)
    {
        std::vector<Json> kids;

        do
        {
            auto k = andExpr(depth);

            if (!k)
            {
                return std::nullopt;
            }

            kids.push_back(std::move(*k));
        } while (atWord("or") && (take(), true));

        return group("any", std::move(kids));
    }

    Node andExpr(int depth)
    {
        std::vector<Json> kids;

        do
        {
            auto k = unary(depth);

            if (!k)
            {
                return std::nullopt;
            }

            kids.push_back(std::move(*k));
        } while (atWord("and") && (take(), true));

        return group("all", std::move(kids));
    }

    Node unary(int depth)
    {
        if (depth > ComplianceRule::kMaxDepth * 2)
        {
            report(peek(), "nested too deeply");
            return std::nullopt;
        }

        if (atWord("not"))
        {
            take();
            auto inner = unary(depth + 1);

            if (!inner)
            {
                return std::nullopt;
            }

            Json o;
            o.set("not", std::move(*inner));
            return o;
        }

        if (peek().kind == Token::LParen)
        {
            take();
            auto inner = orExpr(depth + 1);

            if (!inner)
            {
                return std::nullopt;
            }

            const Token close = take();
            if (close.kind != Token::RParen)
            {
                report(close, "expected ')', found " + describe(close));
                return std::nullopt;
            }

            return inner;
        }

        return condition();
    }

    static bool isKeyword(const std::string& w)
    {
        const auto k = RuleSchema::keywords();
        return std::find(k.begin(), k.end(), w) != k.end();
    }

    Node condition()
    {
        const Token path = take();

        if (path.kind != Token::Word || isKeyword(path.text))
        {
            report(path, "expected a field such as disk.free, found " + describe(path));
            return std::nullopt;
        }

        std::string why;
        const auto field = RuleSchema::resolve(path.text, &why);

        if (!field)
        {
            report(path, why);
            return std::nullopt;
        }

        const FieldType type = field->field->type;
        const Token op = take();
        Condition c;
        c.fact = field->factKey;

        if (isWord(op, "exists") || isWord(op, "missing"))
        {
            c.op = op.text == "exists" ? RuleOp::Present : RuleOp::Absent;
            return RuleParser::conditionToJson(c);
        }

        const bool opToken = op.kind == Token::Op || isWord(op, "contains") || isWord(op, "startswith");
        if (!opToken)
        {
            report(op, "expected an operator after " + path.text + ", found " + describe(op));
            return std::nullopt;
        }

        if (!RuleSchema::allows(type, op.text))
        {
            const std::string t = RuleSchema::typeName(type);
            report(op, "'" + op.text + "' does not apply to " + t + " fields; " + t + " allows " +
                           Text::join(RuleSchema::operatorsFor(type), ", ") + ", exists, missing");
            return std::nullopt;
        }

        auto value = valueFor(*field->field, op.text);

        if (!value)
        {
            return std::nullopt;
        }

        c.op = RuleSchema::ruleOp(type, op.text);
        c.value = std::move(*value);
        return RuleParser::conditionToJson(c);
    }

    std::optional<Json> valueFor(const FieldDef& f, const std::string& op)
    {
        const Token v = take();
        switch (f.type)
        {
        case FieldType::Text:
            if (v.kind != Token::String)
            {
                report(v, "text is written in quotes, found " + describe(v));
                return std::nullopt;
            }

            if ((op == "contains" || op == "startswith") && v.text.empty())
            {
                report(v, "'" + op + "' needs some text to look for");
                return std::nullopt;
            }

            return Json(v.text);
        case FieldType::Package:
            if (v.kind != Token::String)
            {
                report(v, "a package version is written in quotes, found " + describe(v));
                return std::nullopt;
            }

            if (op != "contains" && op != "startswith" && !PackageVersion::validAnywhere(v.text))
            {
                report(v, "\"" + v.text + "\" is not a package version");
                return std::nullopt;
            }

            if (v.text.empty())
            {
                report(v, "'" + op + "' needs some text to look for");
                return std::nullopt;
            }

            return Json(v.text);
        case FieldType::Choice:
            if (v.kind == Token::String && std::find(f.choices.begin(), f.choices.end(), v.text) != f.choices.end())
            {
                return Json(v.text);
            }

            report(v, "expected \"" + Text::join(f.choices, "\" or \"") + "\", found " + describe(v));
            return std::nullopt;
        case FieldType::Bool:
            if (isWord(v, "true") || isWord(v, "false"))
            {
                return Json(v.text == "true");
            }

            report(v, "expected true or false, found " + describe(v));
            return std::nullopt;
        case FieldType::Version:
            if (v.kind != Token::Version || !base::Version::parse(v.text))
            {
                report(v, "expected a version like 1.2.0, found " + describe(v));
                return std::nullopt;
            }

            return Json(v.text);
        case FieldType::Number:
            if (v.kind != Token::Number)
            {
                report(v, "expected a number, found " + describe(v));
                return std::nullopt;
            }

            return number(v);
        case FieldType::Size:
        case FieldType::Duration:
            return quantity(f, v);
        }

        return std::nullopt;
    }

    std::optional<Json> quantity(const FieldDef& f, const Token& v)
    {
        if (v.kind != Token::Number)
        {
            report(v, "expected a " + RuleSchema::typeName(f.type) + " such as " +
                          (f.type == FieldType::Size ? "10 GB" : "30 m") + ", found " + describe(v));
            return std::nullopt;
        }

        const Token unit = take();
        const Unit* u = unit.kind == Token::Word ? RuleSchema::findUnit(f.type, unit.text) : nullptr;

        if (!u)
        {
            std::vector<std::string> names;

            for (const Unit& k : f.type == FieldType::Size ? RuleSchema::sizeUnits() : RuleSchema::durationUnits())
            {
                names.push_back(k.name);
            }

            report(unit,
                   "expected a unit (" + Text::join(names, ", ") + ") after " + v.text + ", found " + describe(unit));
            return std::nullopt;
        }

        const auto n = number(v);

        if (!n)
        {
            return std::nullopt;
        }

        return Json(n->asNumber() * u->factor / RuleSchema::findUnit(f.type, f.baseUnit)->factor);
    }

    std::optional<Json> number(const Token& t)
    {
        double d = 0;
        std::from_chars(t.text.data(), t.text.data() + t.text.size(), d); // the lexer only makes \d+(\.\d+)?

        if (!std::isfinite(d) || d > 1e12)
        {
            report(t, "number too large");
            return std::nullopt;
        }

        return Json(d);
    }

    const std::u16string& m_text;
    std::vector<Diagnostic>* m_errors;
    std::vector<Token> m_t;
    size_t m_pos = 0;
    std::set<std::string> m_ids;
};

// ---- printer -----------------------------------------------------------------------------------------------------

class Printer
{
public:
    static std::string quoted(std::string_view s)
    {
        return "\"" + Text::replaceAll(Text::replaceAll(s, "\\", "\\\\"), "\"", "\\\"") + "\"";
    }

    static std::string plain(double d)
    {
        char buf[32];
        std::snprintf(buf, sizeof buf, "%.12g", d);
        return buf;
    }

    // 86400 s -> "1 d", 0.5 GB -> "512 MB": the largest unit that gives a short exact number.
    static std::string quantity(double base, const FieldDef& f)
    {
        const std::vector<Unit>& units =
            f.type == FieldType::Size ? RuleSchema::sizeUnits() : RuleSchema::durationUnits();
        const double baseFactor = RuleSchema::findUnit(f.type, f.baseUnit)->factor;
        for (const bool wholeOnly : { true, false }) // prefer "90 s" to "1.5 m"
        {
            for (auto it = units.crbegin(); it != units.crend(); ++it)
            {
                const double q = base * baseFactor / it->factor;
                const double step = wholeOnly ? 1 : 1000;
                if (q >= 1 && std::abs(q * step - std::round(q * step)) < 1e-6 * step)
                {
                    return plain(q) + " " + it->name;
                }
            }
        }

        return plain(base) + " " + f.baseUnit;
    }

    static std::optional<std::string> value(FieldType t, const FieldDef& field, const Json& v)
    {
        switch (t)
        {
        case FieldType::Package:
        case FieldType::Text:
            if (!v.isString())
            {
                return std::nullopt;
            }

            return quoted(v.asString());
        case FieldType::Choice:
            if (!v.isString() ||
                std::find(field.choices.begin(), field.choices.end(), v.asString()) == field.choices.end())
            {
                return std::nullopt;
            }

            return quoted(v.asString());
        case FieldType::Bool:
            if (!v.isBool())
            {
                return std::nullopt;
            }

            return std::string(v.asBool() ? "true" : "false");
        case FieldType::Version:
            if (!v.isString() || !base::Version::parse(v.asString()))
            {
                return std::nullopt;
            }

            return v.asString();
        case FieldType::Number:
            if (!v.isNumber())
            {
                return std::nullopt;
            }

            return plain(v.asNumber());
        case FieldType::Size:
        case FieldType::Duration:
            if (!v.isNumber())
            {
                return std::nullopt;
            }

            return quantity(v.asNumber(), field);
        }

        return std::nullopt;
    }

    static std::optional<std::string> condition(const Condition& c)
    {
        const std::string path = RuleSchema::pathFor(c.fact);

        if (path.empty())
        {
            return std::nullopt;
        }

        const auto field = RuleSchema::resolve(path);

        if (!field)
        {
            return std::nullopt;
        }

        if (c.op == RuleOp::Present)
        {
            return path + " exists";
        }

        if (c.op == RuleOp::Absent)
        {
            return path + " missing";
        }

        const FieldType t = field->field->type;
        const std::string op = RuleSchema::opText(t, c.op);

        if (op.empty())
        {
            return std::nullopt;
        }

        const auto v = value(t, *field->field, c.value);

        if (!v)
        {
            return std::nullopt;
        }

        return path + " " + op + " " + *v;
    }

    // Precedence: 0 = or, 1 = and, 2 = not/leaf. A child that binds looser than its parent needs parentheses.
    static std::optional<std::string> node(const Json& n, int parentPrec)
    {
        const auto joinKids = [&](const char* key, const char* word, int prec) -> std::optional<std::string>
        {
            std::vector<std::string> parts;

            for (const Json& k : n[key].array())
            {
                const auto s = node(k, prec + 1);

                if (!s)
                {
                    return std::nullopt;
                }

                parts.push_back(*s);
            }

            const std::string text = Text::join(parts, std::string(" ") + word + " ");
            return prec < parentPrec ? "(" + text + ")" : text;
        };

        if (n.contains("any"))
        {
            return joinKids("any", "or", 0);
        }

        if (n.contains("all"))
        {
            return joinKids("all", "and", 1);
        }

        if (n.contains("not"))
        {
            const auto inner = node(n["not"], 2);
            return inner ? std::optional<std::string>("not " + *inner) : std::nullopt;
        }

        const auto c = RuleParser::conditionFromJson(n);
        return c ? condition(*c) : std::nullopt;
    }
};

} // namespace

std::vector<Token> RuleLanguage::tokenize(std::string_view text, std::vector<Diagnostic>* errors)
{
    const std::u16string u = Text::toUtf16(text);
    return Lexer(u, errors).run();
}

RuleLanguage::Result RuleLanguage::parse(std::string_view text)
{
    Result res;
    const std::u16string u = Text::toUtf16(text);

    if (int(u.size()) > kMaxChars)
    {
        res.errors.push_back(
            diagnosticAt(u, kMaxChars, 1, "rules are limited to " + std::to_string(kMaxChars) + " characters"));
        return res;
    }

    const std::vector<Token> tokens = Lexer(u, &res.errors).run();
    Parser parser(u, tokens, &res.errors);
    std::vector<ComplianceRule> rules = parser.file();
    std::stable_sort(res.errors.begin(), res.errors.end(),
                     [](const Diagnostic& a, const Diagnostic& b)
                     {
                         return a.offset < b.offset;
                     });

    if (res.errors.empty())
    {
        res.rules = std::move(rules);
    }

    return res;
}

std::string RuleLanguage::Search::problem() const
{
    if (errors.empty())
    {
        return {};
    }

    return "column " + std::to_string(errors.front().column) + ": " + errors.front().message;
}

RuleLanguage::Search RuleLanguage::parseCondition(std::string_view text)
{
    Search res;
    const std::u16string u = Text::toUtf16(text);

    if (u.size() > std::size_t(kMaxConditionChars))
    {
        res.errors.push_back(
            diagnosticAt(u, kMaxConditionChars, 1,
                         "a condition is limited to " + std::to_string(kMaxConditionChars) + " characters"));
        return res;
    }

    const std::vector<Token> tokens = Lexer(u, &res.errors).run();
    auto node = Parser(u, tokens, &res.errors).search();
    std::stable_sort(res.errors.begin(), res.errors.end(),
                     [](const Diagnostic& a, const Diagnostic& b)
                     {
                         return a.offset < b.offset;
                     });

    if (res.errors.empty() && node)
    {
        res.expr = std::move(*node);
    }

    return res;
}

std::optional<std::string> RuleLanguage::printRule(const ComplianceRule& r)
{
    const auto body = Printer::node(r.hasExpr() ? r.expr : RuleParser::conditionToJson(r), 0);

    if (!body)
    {
        return std::nullopt;
    }

    std::string head = "rule " + r.id;

    if (r.title != r.id)
    {
        head += " " + Printer::quoted(r.title);
    }

    if (!r.hostGroup.empty())
    {
        head += " for group " + Printer::quoted(r.hostGroup);
    }

    return head + ": " + *body;
}

std::string RuleLanguage::print(const std::vector<ComplianceRule>& rules, std::vector<std::string>* unwritable)
{
    std::vector<std::string> lines;

    for (const ComplianceRule& r : rules)
    {
        if (const auto s = printRule(r))
        {
            lines.push_back(*s);
        }
        else if (unwritable)
        {
            unwritable->push_back(r.id);
        }
    }

    return Text::join(lines, "\n") + (lines.empty() ? "" : "\n");
}

} // namespace updraft::fleet
