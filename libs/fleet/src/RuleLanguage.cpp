#include "updraft/fleet/RuleLanguage.h"
#include "updraft/core/Version.h"
#include "updraft/fleet/RuleSchema.h"
#include "updraft/core/QtJson.h"

#include <QJsonArray>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>
#include <cmath>

namespace updraft::fleet {

namespace {

Diagnostic diagnosticAt(const QString &text, int offset, int length, const QString &message)
{
    Diagnostic d;
    d.offset = offset;
    d.length = std::max(1, length);
    d.message = message;
    const int upto = std::min<int>(offset, text.size());
    const int lastNewline = text.lastIndexOf(u'\n', upto - 1);
    d.line = int(text.left(upto).count(u'\n')) + 1;
    d.column = upto - (upto > 0 && lastNewline >= 0 ? lastNewline + 1 : 0) + 1;
    return d;
}

bool isWordChar(QChar c) { return c.isLetterOrNumber() && c.unicode() < 128 ? true : (c == u'.' || c == u'_' || c == u'-'); }
bool isRunChar(QChar c) { return isWordChar(c) || c == u'+'; }

// ---- lexer -------------------------------------------------------------------------------------------------------

class Lexer {
public:
    Lexer(const QString &text, QList<Diagnostic> *errors) : m_text(text), m_errors(errors) {}

    QList<Token> run()
    {
        while (m_pos < m_text.size()) {
            const QChar c = m_text[m_pos];
            if (c.isSpace()) { ++m_pos; continue; }
            if (c == u'#') comment();
            else if (c == u'"') string();
            else if (c.isDigit()) numberOrVersion();
            else if (c.unicode() < 128 && c.isLetter()) word();
            else punctuation(c);
        }
        return m_out;
    }

private:
    void push(Token::Kind k, int start, int end, const QString &text) { m_out.append({k, start, end - start, text}); }
    void error(int start, int end, const QString &msg)
    {
        push(Token::Error, start, end, m_text.mid(start, end - start));
        if (m_errors) m_errors->append(diagnosticAt(m_text, start, end - start, msg));
    }

    void comment()
    {
        const int start = m_pos;
        while (m_pos < m_text.size() && m_text[m_pos] != u'\n') ++m_pos;
        push(Token::Comment, start, m_pos, m_text.mid(start, m_pos - start));
    }

    void string()
    {
        const int start = m_pos++;
        QString value;
        while (m_pos < m_text.size() && m_text[m_pos] != u'"' && m_text[m_pos] != u'\n') {
            if (m_text[m_pos] == u'\\') {
                if (m_pos + 1 >= m_text.size() || (m_text[m_pos + 1] != u'"' && m_text[m_pos + 1] != u'\\')) { error(m_pos, m_pos + 2, QStringLiteral("only \\\" and \\\\ can follow a backslash")); ++m_pos; continue; }
                ++m_pos;
            }
            value += m_text[m_pos++];
        }
        if (m_pos >= m_text.size() || m_text[m_pos] != u'"') { error(start, m_pos, QStringLiteral("this text is missing its closing quote")); return; }
        ++m_pos;
        if (value.size() > 200) { error(start, m_pos, QStringLiteral("text longer than 200 characters")); return; }
        push(Token::String, start, m_pos, value);
    }

    void word()
    {
        const int start = m_pos;
        while (m_pos < m_text.size() && isWordChar(m_text[m_pos])) ++m_pos;
        push(Token::Word, start, m_pos, m_text.mid(start, m_pos - start));
    }

    // 10 -> Number, 10GB -> Number + Word, 1.2.0 / 1.2.0-beta.1 -> Version
    void numberOrVersion()
    {
        static const QRegularExpression numRe(QStringLiteral("^\\d+(\\.\\d+)?$"));
        static const QRegularExpression withUnit(QStringLiteral("^(\\d+(?:\\.\\d+)?)([A-Za-z]+)$"));
        const int start = m_pos;
        while (m_pos < m_text.size() && isRunChar(m_text[m_pos])) ++m_pos;
        const QString run = m_text.mid(start, m_pos - start);
        if (numRe.match(run).hasMatch()) { push(Token::Number, start, m_pos, run); return; }
        if (const auto m = withUnit.match(run); m.hasMatch()) {
            push(Token::Number, start, start + m.captured(1).size(), m.captured(1));
            push(Token::Word, start + m.captured(1).size(), m_pos, m.captured(2));
            return;
        }
        push(Token::Version, start, m_pos, run);
    }

    void punctuation(QChar c)
    {
        const int start = m_pos++;
        const QChar next = m_pos < m_text.size() ? m_text[m_pos] : QChar();
        switch (c.unicode()) {
        case '(': push(Token::LParen, start, m_pos, "("); return;
        case ')': push(Token::RParen, start, m_pos, ")"); return;
        case ':': push(Token::Colon, start, m_pos, ":"); return;
        case '<': case '>':
            if (next == u'=') ++m_pos;
            push(Token::Op, start, m_pos, m_text.mid(start, m_pos - start));
            return;
        case '=':
            if (next == u'=') { ++m_pos; push(Token::Op, start, m_pos, "=="); return; }
            error(start, m_pos, QStringLiteral("use == to compare"));
            return;
        case '!':
            if (next == u'=') { ++m_pos; push(Token::Op, start, m_pos, "!="); return; }
            error(start, m_pos, QStringLiteral("use 'not' to negate, or != to compare"));
            return;
        default: break;
        }
        error(start, m_pos, QStringLiteral("unexpected character '%1'").arg(c));
    }

    const QString &m_text;
    QList<Diagnostic> *m_errors;
    int m_pos = 0;
    QList<Token> m_out;
};

// ---- parser ------------------------------------------------------------------------------------------------------

struct Quantity { double base = 0; };

class Parser {
public:
    Parser(const QString &text, QList<Token> tokens, QList<Diagnostic> *errors) : m_text(text), m_errors(errors)
    {
        for (const Token &t : tokens) if (t.kind != Token::Comment) m_t.append(t);
        m_t.append({Token::Error, int(text.size()), 0, {}});   // end marker: kind Error with length 0
    }

    QList<ComplianceRule> file()
    {
        QList<ComplianceRule> rules;
        while (!atEnd()) {
            if (rules.size() >= RuleLanguage::kMaxRules) { report(peek(), QStringLiteral("more than %1 rules").arg(RuleLanguage::kMaxRules)); break; }
            if (const auto r = rule()) rules << *r;
            else resync();
        }
        return rules;
    }

private:
    bool atEnd() const { return m_pos >= m_t.size() - 1; }
    const Token &peek(int ahead = 0) const { return m_t[std::min<int>(m_pos + ahead, m_t.size() - 1)]; }
    bool isWord(const Token &t, const char *w) const { return t.kind == Token::Word && t.text == QLatin1String(w); }
    bool atWord(const char *w) const { return isWord(peek(), w); }
    const Token &take() { const Token &t = peek(); if (!atEnd()) ++m_pos; return t; }

    // An Error token has been reported by the lexer already.
    void report(const Token &t, const QString &msg)
    {
        if (t.kind == Token::Error && t.length > 0) return;
        m_errors->append(diagnosticAt(m_text, t.offset, t.length ? t.length : 1, msg));
    }

    static QString describe(const Token &t) { return t.length == 0 ? QStringLiteral("the end") : QStringLiteral("'%1'").arg(t.kind == Token::String ? QStringLiteral("\"%1\"").arg(t.text) : t.text); }

    void resync() { while (!atEnd() && !atWord("rule")) ++m_pos; }

    std::optional<ComplianceRule> rule()
    {
        const Token head = take();
        if (!isWord(head, "rule")) { report(head, QStringLiteral("expected 'rule', found %1").arg(describe(head))); return std::nullopt; }
        static const QRegularExpression idRe(QStringLiteral("^[a-z0-9._-]{1,40}$"));
        const Token id = take();
        const bool idKind = id.kind == Token::Word || id.kind == Token::Number || id.kind == Token::Version;
        if (!idKind || !idRe.match(id.text).hasMatch()) { report(id, QStringLiteral("a rule needs an id of 1-40 characters from a-z 0-9 . _ - ; found %1").arg(describe(id))); return std::nullopt; }
        if (m_ids.contains(id.text)) { report(id, QStringLiteral("there is already a rule '%1'").arg(id.text)); return std::nullopt; }
        m_ids.insert(id.text);
        ComplianceRule r;
        r.id = id.text.toStdString();
        r.title = r.id;
        if (peek().kind == Token::String) {
            const Token title = take();
            if (title.text.isEmpty() || title.text.size() > 120) { report(title, QStringLiteral("a title is 1-120 characters")); return std::nullopt; }
            r.title = title.text.toStdString();
        }
        if (atWord("for")) {
            take();
            if (!atWord("group")) { report(peek(), QStringLiteral("expected 'group' after 'for', found %1").arg(describe(peek()))); return std::nullopt; }
            take();
            static const QRegularExpression groupRe(QStringLiteral("^[A-Za-z0-9._-]{1,40}$"));
            const Token g = take();
            if (g.kind != Token::String || !groupRe.match(g.text).hasMatch()) { report(g, QStringLiteral("expected a group name in quotes (letters, digits . _ -), found %1").arg(describe(g))); return std::nullopt; }
            r.hostGroup = g.text.toStdString();
        }
        const Token colon = take();
        if (colon.kind != Token::Colon) { report(colon, QStringLiteral("expected ':' before the condition, found %1").arg(describe(colon))); return std::nullopt; }
        const auto node = orExpr(0);
        if (!node) return std::nullopt;
        if (!atEnd() && !atWord("rule")) { report(peek(), QStringLiteral("expected 'and', 'or' or the next 'rule', found %1").arg(describe(peek()))); return std::nullopt; }
        std::string why;
        int leaves = 0;
        const base::Json tree = QtJson::fromQt(*node);
        if (!RuleParser::validExpr(tree, 1, &leaves, &why)) { report(id, QString::fromStdString(why)); return std::nullopt; }
        if (tree.contains("fact")) static_cast<Condition &>(r) = *RuleParser::conditionFromJson(tree);
        else r.expr = tree;
        return r;
    }

    using Node = std::optional<QJsonObject>;

    Node group(const char *key, const QList<QJsonObject> &kids)
    {
        if (kids.size() == 1) return kids.first();
        QJsonArray a;
        for (const QJsonObject &k : kids) a.append(k);
        return QJsonObject{{key, a}};
    }

    Node orExpr(int depth)
    {
        QList<QJsonObject> kids;
        do {
            const auto k = andExpr(depth);
            if (!k) return std::nullopt;
            kids << *k;
        } while (atWord("or") && (take(), true));
        return group("any", kids);
    }

    Node andExpr(int depth)
    {
        QList<QJsonObject> kids;
        do {
            const auto k = unary(depth);
            if (!k) return std::nullopt;
            kids << *k;
        } while (atWord("and") && (take(), true));
        return group("all", kids);
    }

    Node unary(int depth)
    {
        if (depth > ComplianceRule::kMaxDepth * 2) { report(peek(), QStringLiteral("nested too deeply")); return std::nullopt; }
        if (atWord("not")) {
            take();
            const auto inner = unary(depth + 1);
            return inner ? Node(QJsonObject{{"not", *inner}}) : std::nullopt;
        }
        if (peek().kind == Token::LParen) {
            take();
            const auto inner = orExpr(depth + 1);
            if (!inner) return std::nullopt;
            const Token close = take();
            if (close.kind != Token::RParen) { report(close, QStringLiteral("expected ')', found %1").arg(describe(close))); return std::nullopt; }
            return inner;
        }
        return condition();
    }

    Node condition()
    {
        const Token path = take();
        if (path.kind != Token::Word || RuleSchema::keywords().contains(path.text)) { report(path, QStringLiteral("expected a field such as disk.free, found %1").arg(describe(path))); return std::nullopt; }
        QString why;
        const auto field = RuleSchema::resolve(path.text, &why);
        if (!field) { report(path, why); return std::nullopt; }
        const FieldType type = field->field->type;
        const Token op = take();
        if (isWord(op, "exists") || isWord(op, "missing"))
            return QJsonObject{{"fact", field->factKey}, {"op", QString::fromStdString(RuleParser::opName(op.text == u"exists" ? RuleOp::Present : RuleOp::Absent))}};
        const bool opToken = op.kind == Token::Op || isWord(op, "contains") || isWord(op, "startswith");
        if (!opToken) { report(op, QStringLiteral("expected an operator after %1, found %2").arg(path.text, describe(op))); return std::nullopt; }
        if (!RuleSchema::allows(type, op.text)) {
            report(op, QStringLiteral("'%1' does not apply to %2 fields; %2 allows %3, exists, missing").arg(op.text, RuleSchema::typeName(type), RuleSchema::operatorsFor(type).join(QStringLiteral(", "))));
            return std::nullopt;
        }
        const auto value = valueFor(*field->field, op.text);
        if (!value) return std::nullopt;
        Condition c;
        c.fact = field->factKey.toStdString();
        c.op = RuleSchema::ruleOp(type, op.text);
        c.value = QtJson::fromQt(QJsonValue::fromVariant(*value));
        return QtJson::toQt(RuleParser::conditionToJson(c)).toObject();
    }

    std::optional<QVariant> valueFor(const FieldDef &f, const QString &op)
    {
        const Token v = take();
        switch (f.type) {
        case FieldType::Text:
            if (v.kind != Token::String) { report(v, QStringLiteral("text is written in quotes, found %1").arg(describe(v))); return std::nullopt; }
            if ((op == u"contains" || op == u"startswith") && v.text.isEmpty()) { report(v, QStringLiteral("'%1' needs some text to look for").arg(op)); return std::nullopt; }
            return QVariant(v.text);
        case FieldType::Bool:
            if (isWord(v, "true") || isWord(v, "false")) return QVariant(v.text == u"true");
            report(v, QStringLiteral("expected true or false, found %1").arg(describe(v)));
            return std::nullopt;
        case FieldType::Version:
            if (v.kind != Token::Version || !Version::parse(v.text)) { report(v, QStringLiteral("expected a version like 1.2.0, found %1").arg(describe(v))); return std::nullopt; }
            return QVariant(v.text);
        case FieldType::Number:
            if (v.kind != Token::Number) { report(v, QStringLiteral("expected a number, found %1").arg(describe(v))); return std::nullopt; }
            return number(v);
        case FieldType::Size:
        case FieldType::Duration: {
            if (v.kind != Token::Number) { report(v, QStringLiteral("expected a %1 such as %2, found %3").arg(RuleSchema::typeName(f.type), f.type == FieldType::Size ? "10 GB" : "30 m", describe(v))); return std::nullopt; }
            const Token unit = take();
            const Unit *u = unit.kind == Token::Word ? RuleSchema::findUnit(f.type, unit.text) : nullptr;
            if (!u) {
                QStringList names;
                for (const Unit &k : f.type == FieldType::Size ? RuleSchema::sizeUnits() : RuleSchema::durationUnits()) names << k.name;
                report(unit, QStringLiteral("expected a unit (%1) after %2, found %3").arg(names.join(QStringLiteral(", ")), v.text, describe(unit)));
                return std::nullopt;
            }
            const auto n = number(v);
            if (!n) return std::nullopt;
            const double baseFactor = f.type == FieldType::Size ? RuleSchema::findUnit(f.type, f.baseUnit)->factor : RuleSchema::findUnit(f.type, f.baseUnit)->factor;
            return QVariant(n->toDouble() * u->factor / baseFactor);
        }
        }
        return std::nullopt;
    }

    std::optional<QVariant> number(const Token &t)
    {
        const double d = t.text.toDouble();
        if (!std::isfinite(d) || d > 1e12) { report(t, QStringLiteral("number too large")); return std::nullopt; }
        return QVariant(d);
    }

    const QString &m_text;
    QList<Diagnostic> *m_errors;
    QList<Token> m_t;
    int m_pos = 0;
    QSet<QString> m_ids;
};

// ---- printer -----------------------------------------------------------------------------------------------------

QString quoted(const QString &s)
{
    QString out = s;
    out.replace(u'\\', QStringLiteral("\\\\")).replace(u'"', QStringLiteral("\\\""));
    return QLatin1Char('"') + out + QLatin1Char('"');
}

QString plain(double d) { return QString::number(d, 'g', 12); }

// 86400 s -> "1 d", 0.5 GB -> "512 MB": the largest unit that gives a short exact number.
QString quantity(double base, const FieldDef &f)
{
    const QList<Unit> &units = f.type == FieldType::Size ? RuleSchema::sizeUnits() : RuleSchema::durationUnits();
    const double baseFactor = RuleSchema::findUnit(f.type, f.baseUnit)->factor;
    for (const bool wholeOnly : {true, false})   // prefer "90 s" to "1.5 m"
        for (auto it = units.crbegin(); it != units.crend(); ++it) {
            const double q = base * baseFactor / it->factor;
            const double step = wholeOnly ? 1 : 1000;
            if (q >= 1 && std::abs(q * step - std::round(q * step)) < 1e-6 * step) return plain(q) + u' ' + it->name;
        }
    return plain(base) + u' ' + f.baseUnit;
}

std::optional<QString> printCondition(const Condition &cond)
{
    struct { QString fact; RuleOp op; QVariant value; } c{QString::fromStdString(cond.fact), cond.op, QtJson::toQt(cond.value).toVariant()};
    const QString path = RuleSchema::pathFor(c.fact);
    if (path.isEmpty()) return std::nullopt;
    const auto field = RuleSchema::resolve(path);
    if (!field) return std::nullopt;
    if (c.op == RuleOp::Present) return path + QStringLiteral(" exists");
    if (c.op == RuleOp::Absent) return path + QStringLiteral(" missing");
    const FieldType t = field->field->type;
    const QString op = RuleSchema::opText(t, c.op);
    if (op.isEmpty()) return std::nullopt;
    QString value;
    bool numeric = false;
    const double d = c.value.toDouble(&numeric);
    switch (t) {
    case FieldType::Text: if (c.value.typeId() != QMetaType::QString) return std::nullopt; value = quoted(c.value.toString()); break;
    case FieldType::Bool: if (c.value.typeId() != QMetaType::Bool) return std::nullopt; value = c.value.toBool() ? QStringLiteral("true") : QStringLiteral("false"); break;
    case FieldType::Version: if (c.value.typeId() != QMetaType::QString || !Version::parse(c.value.toString())) return std::nullopt; value = c.value.toString(); break;
    case FieldType::Number: if (!numeric || c.value.typeId() == QMetaType::QString) return std::nullopt; value = plain(d); break;
    case FieldType::Size: case FieldType::Duration: if (!numeric || c.value.typeId() == QMetaType::QString) return std::nullopt; value = quantity(d, *field->field); break;
    }
    return QStringLiteral("%1 %2 %3").arg(path, op, value);
}

// Precedence: 0 = or, 1 = and, 2 = not/leaf. A child that binds looser than its parent needs parentheses.
std::optional<QString> printNode(const QJsonObject &n, int parentPrec)
{
    const auto joinKids = [&](const char *key, const char *word, int prec) -> std::optional<QString> {
        QStringList parts;
        for (const QJsonValue &k : n.value(QLatin1String(key)).toArray()) {
            const auto s = printNode(k.toObject(), prec + 1);
            if (!s) return std::nullopt;
            parts << *s;
        }
        const QString text = parts.join(QStringLiteral(" %1 ").arg(QLatin1String(word)));
        return prec < parentPrec ? QStringLiteral("(%1)").arg(text) : text;
    };
    if (n.contains(u"any")) return joinKids("any", "or", 0);
    if (n.contains(u"all")) return joinKids("all", "and", 1);
    if (n.contains(u"not")) {
        const auto inner = printNode(n.value(u"not").toObject(), 2);
        return inner ? std::optional<QString>(QStringLiteral("not ") + *inner) : std::nullopt;
    }
    const auto c = RuleParser::conditionFromJson(QtJson::fromQt(n));
    return c ? printCondition(*c) : std::nullopt;
}

} // namespace

QList<Token> RuleLanguage::tokenize(const QString &text, QList<Diagnostic> *errors) { return Lexer(text, errors).run(); }

RuleLanguage::Result RuleLanguage::parse(const QString &text)
{
    Result res;
    if (text.size() > kMaxChars) {
        res.errors << diagnosticAt(text, kMaxChars, 1, QStringLiteral("rules are limited to %1 characters").arg(kMaxChars));
        return res;
    }
    const QList<Token> tokens = tokenize(text, &res.errors);
    Parser parser(text, tokens, &res.errors);
    const QList<ComplianceRule> rules = parser.file();
    std::stable_sort(res.errors.begin(), res.errors.end(), [](const Diagnostic &a, const Diagnostic &b) { return a.offset < b.offset; });
    if (res.errors.isEmpty()) res.rules = rules;
    return res;
}

std::optional<QString> RuleLanguage::printRule(const ComplianceRule &r)
{
    const QJsonObject node = QtJson::toQt(r.hasExpr() ? r.expr : RuleParser::conditionToJson(r)).toObject();
    const auto body = printNode(node, 0);
    if (!body) return std::nullopt;
    QString head = QStringLiteral("rule %1").arg(QString::fromStdString(r.id));
    if (r.title != r.id) head += u' ' + quoted(QString::fromStdString(r.title));
    if (!r.hostGroup.empty()) head += QStringLiteral(" for group %1").arg(quoted(QString::fromStdString(r.hostGroup)));
    return head + QStringLiteral(": ") + *body;
}

QString RuleLanguage::print(const QList<ComplianceRule> &rules, QStringList *unwritable)
{
    QStringList lines;
    for (const ComplianceRule &r : rules) {
        if (const auto s = printRule(r)) lines << *s;
        else if (unwritable) *unwritable << QString::fromStdString(r.id);
    }
    return lines.join(u'\n') + (lines.isEmpty() ? QString() : QStringLiteral("\n"));
}

} // namespace updraft::fleet
