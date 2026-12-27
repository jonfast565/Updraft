#include "Statements.h"

#include "TokenReader.h"

#include <algorithm>
#include <cctype>

namespace conventions {

namespace {

bool isAny(const Token &token, std::initializer_list<std::string_view> all)
{
    return token.isCode() && std::find(all.begin(), all.end(), token.text) != all.end();
}

} // namespace

Statements::Statements(const std::string &text) : m_tokens(TokenReader::read(text)) {}

// Where the statement after a keyword starts; past the end when `keyword` is none.
std::size_t Statements::bodyOf(std::size_t keyword) const
{
    const Token &token = m_tokens[keyword];
    const std::size_t after = next(keyword + 1);
    if (after >= m_tokens.size()) {
        return after;
    }
    if (token.is("else")) {
        return m_tokens[after].is("if") ? m_tokens.size() : after;
    }
    if (token.is("do")) {
        return after;
    }
    if (!token.is("if") && !token.is("for") && !token.is("while")) {
        return m_tokens.size();
    }
    std::size_t open = after;
    if (m_tokens[open].is("constexpr")) {
        open = next(open + 1);
    }
    if (open >= m_tokens.size() || !m_tokens[open].is("(")) {
        return m_tokens.size();
    }
    const std::size_t body = next(closing(open) + 1);
    const bool endsDo = token.is("while") && body < m_tokens.size() && m_tokens[body].is(";");
    return endsDo ? m_tokens.size() : body;
}

std::size_t Statements::endOfStatement(std::size_t at) const
{
    const std::size_t body = bodyOf(at);
    if (body < m_tokens.size()) {
        std::size_t last = m_tokens[body].is("{") ? closing(body) : endOfStatement(body);
        const std::size_t after = next(last + 1);
        if (m_tokens[at].is("if") && after < m_tokens.size() && m_tokens[after].is("else")) {
            const std::size_t other = next(after + 1);
            return m_tokens[other].is("{") ? closing(other) : endOfStatement(other);
        }
        if (m_tokens[at].is("do")) {
            while (last < m_tokens.size() && !m_tokens[last].is(";")) {
                ++last;
            }
        }
        return last;
    }
    if (m_tokens[at].is("switch") || m_tokens[at].is("try")) {
        std::size_t open = at;
        while (open < m_tokens.size() && !m_tokens[open].is("{")) {
            ++open;
        }
        std::size_t last = closing(open);
        for (std::size_t after = next(last + 1); after < m_tokens.size() && m_tokens[after].is("catch");
             after = next(last + 1)) {
            while (!m_tokens[after].is("{")) {
                ++after;
            }
            last = closing(after);
        }
        return last;
    }
    for (std::size_t i = at; i < m_tokens.size(); ++i) {
        if (m_tokens[i].is("(") || m_tokens[i].is("{") || m_tokens[i].is("[")) {
            i = closing(i);
        } else if (m_tokens[i].is(";")) {
            return i;
        }
    }
    return m_tokens.size();
}

std::size_t Statements::closing(std::size_t open) const
{
    int depth = 0;
    for (std::size_t i = open; i < m_tokens.size(); ++i) {
        const Token &token = m_tokens[i];
        depth += token.is("(") || token.is("{") || token.is("[") ? 1 : 0;
        depth -= token.is(")") || token.is("}") || token.is("]") ? 1 : 0;
        if (depth == 0) {
            return i;
        }
    }
    return m_tokens.size();
}

std::size_t Statements::next(std::size_t at) const
{
    while (at < m_tokens.size() && !m_tokens[at].isCode()) {
        ++at;
    }
    return at;
}

bool Statements::isCut(std::size_t begin, std::size_t end) const
{
    return std::any_of(m_tokens.begin() + std::ptrdiff_t(begin), m_tokens.begin() + std::ptrdiff_t(end),
                       [](const Token &token) { return token.kind == TokenKind::Directive; });
}

std::vector<Statement> Statements::statementsIn(std::size_t open) const
{
    std::vector<Statement> all;
    const std::size_t close = closing(open);
    bool isFirst = true;

    for (std::size_t i = next(open + 1); i < close;) {
        const std::size_t label = endOfLabel(i);

        if (label < close) {
            i = next(label + 1);
            isFirst = true;
            continue;
        }

        const std::size_t last = std::min(endOf(i), close - 1);
        all.push_back({i, last, isFirst});
        isFirst = false;
        i = next(last + 1);
    }

    return all;
}

std::size_t Statements::endOf(std::size_t at) const
{
    if (m_tokens[at].is("{")) {
        return closing(at);
    }

    if (isMacroBlock(at)) {
        return closing(next(closing(next(at + 1)) + 1));
    }

    return endOfStatement(at);
}

// case Kind::Open: or done:
std::size_t Statements::endOfLabel(std::size_t at) const
{
    const std::size_t after = next(at + 1);

    if (!isAny(m_tokens[at], {"case"})) {
        const bool isLabel = m_tokens[at].isWord() && after < m_tokens.size() && m_tokens[after].is(":");
        return isLabel ? after : m_tokens.size();
    }

    for (std::size_t i = after; i < m_tokens.size(); ++i) {
        if (m_tokens[i].is(":")) {
            return i;
        }
    }

    return m_tokens.size();
}

// SUBCASE("why") {...}
bool Statements::isMacroBlock(std::size_t at) const
{
    const std::size_t open = next(at + 1);
    const bool isCall = m_tokens[at].isWord() && open < m_tokens.size() && m_tokens[open].is("(");

    const bool isMacro = std::none_of(m_tokens[at].text.begin(), m_tokens[at].text.end(),
                                      [](unsigned char c) { return std::islower(c); });
    if (!isCall || !isMacro) { // Agent() {...} in a class is its constructor
        return false;
    }

    const std::size_t body = next(closing(open) + 1);
    return body < m_tokens.size() && m_tokens[body].is("{");
}

// The variables a statement declares: const std::map<int, T> *a = ..., b; or auto [a, b] = ...
std::set<std::string_view> Statements::declared(std::size_t at) const
{
    if (isAny(m_tokens[at], {"return", "throw", "delete", "goto", "else", "using", "typedef", "co_return", "co_await",
                             "co_yield", "new", "emit", "namespace", "break", "continue"})) {
        return {};
    }

    std::size_t i = at;
    int depth = 0;

    for (; i < m_tokens.size(); ++i) {
        const Token &token = m_tokens[i];
        depth += token.is("<") ? 1 : token.is(">") ? -1 : token.is(">>") ? -2 : 0;
        const bool isType = token.isWord() || isAny(token, {"::", "<", ">", ">>", "*", "&", "&&"});

        if (isAny(token, {";", "{", "}"}) || (depth <= 0 && !isType)) {
            break;
        }
    }

    if (i >= m_tokens.size() || i < at + 1) {
        return {};
    }

    std::set<std::string_view> names;

    if (m_tokens[i].is("[") && isAny(m_tokens[i - 1], {"auto", "&", "&&"})) {
        for (++i; i < m_tokens.size() && !m_tokens[i].is("]"); ++i) {
            names.insert(m_tokens[i].text);
        }

        names.erase(",");
        return names;
    }

    const bool isNamed = i > at + 1 && m_tokens[i - 1].isWord() && !m_tokens[i - 2].is("::") &&
                         isAny(m_tokens[i], {"=", ";", "{", "(", "[", ","});

    if (!isNamed) {
        return {};
    }

    names.insert(m_tokens[i - 1].text);

    for (; i < m_tokens.size() && !m_tokens[i].is(";"); ++i) {
        if (isAny(m_tokens[i], {"(", "{", "["})) {
            i = closing(i);
        } else if (m_tokens[i].is(",") && i + 1 < m_tokens.size() && m_tokens[i + 1].isWord()) {
            names.insert(m_tokens[i + 1].text);
        }
    }

    return names;
}

// Not the body of a class or a namespace: A() {...} is a constructor there.
bool Statements::isCode(std::size_t open) const
{
    for (std::size_t i = open; i-- > 0 && !isAny(m_tokens[i], {";", "{", "}", ")"});) {
        if (isAny(m_tokens[i], {"class", "struct", "union", "namespace"})) {
            return false;
        }
    }

    return true;
}

} // namespace conventions
