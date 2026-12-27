#include "Guards.h"

#include "Condition.h"

#include <algorithm>
#include <cctype>

namespace conventions {

namespace {

bool isAny(const Token &token, std::initializer_list<std::string_view> all)
{
    return token.isCode() && std::find(all.begin(), all.end(), token.text) != all.end();
}

} // namespace

Guards::Guards(const std::string &text) : m_text(text), m_statements(text), m_tokens(m_statements.tokens()) {}

std::string Guards::first(const std::string &text)
{
    std::string now = text;

    while (true) { // each change can make the next one possible
        std::optional<std::string> after = Guards(now).changed();

        if (!after) {
            return now;
        }

        now = std::move(*after);
    }
}

std::optional<std::string> Guards::changed() const
{
    for (std::size_t i = 0; i < m_tokens.size(); ++i) {
        if (!m_tokens[i].is("{")) {
            continue;
        }

        const std::size_t next = m_statements.next(i + 1);
        const std::size_t close = m_statements.closing(i);

        if (next >= close || close >= m_tokens.size()) {
            continue;
        }

        const bool hasIf = std::any_of(m_tokens.begin() + std::ptrdiff_t(i), m_tokens.begin() + std::ptrdiff_t(close),
                                       [](const Token &token) { return token.is("if"); });

        if (!hasIf || (around(i) == Around::Other && !m_statements.isCode(i))) {
            continue;
        }

        const std::vector<Statement> all = m_statements.statementsIn(i);

        for (std::size_t j = 0; j < all.size(); ++j) {
            if (auto after = withoutElse(all, j)) {
                return after;
            }
        }

        if (!all.empty()) {
            if (auto after = withGuard(i, all.back())) {
                return after;
            }
        }
    }

    return std::nullopt;
}

// if (a) { return b; } else { c(); }
std::optional<std::string> Guards::withoutElse(const std::vector<Statement> &all, std::size_t at) const
{
    const Statement &statement = all[at];

    if (!isPlainIf(statement.begin) || m_statements.isCut(statement.begin, statement.last)) {
        return std::nullopt;
    }

    const std::size_t open = m_statements.bodyOf(statement.begin);
    const std::size_t close = m_statements.closing(open);
    const std::size_t word = m_statements.next(close + 1);

    if (word > statement.last || !m_tokens[word].is("else") || !endsWithJump(open)) {
        return std::nullopt;
    }

    const std::size_t other = m_statements.next(word + 1);
    const bool isNoted = word != close + 1 || other != word + 1; // a comment about the else
    const std::string before = m_text.substr(0, m_tokens[close].end()) + "\n\n";
    const std::string after = m_text.substr(m_tokens[statement.last].end());

    if (isNoted) {
        return std::nullopt;
    }

    if (m_tokens[other].is("if")) {
        const std::size_t begin = m_tokens[other].begin;
        return before + m_text.substr(begin, m_tokens[statement.last].end() - begin) + after;
    }

    if (!m_tokens[other].is("{") || !canComeOut(other, at + 1 == all.size())) {
        return std::nullopt;
    }

    return before + inside(other) + after;
}

// if (a) { everything that is left to do }
std::optional<std::string> Guards::withGuard(std::size_t open, const Statement &last) const
{
    const Around kind = around(open);

    if (kind == Around::Other || !isPlainIf(last.begin) || m_statements.isCut(last.begin, last.last)) {
        return std::nullopt;
    }

    const std::size_t body = m_statements.bodyOf(last.begin);
    const std::size_t head = m_statements.next(last.begin + 1);
    const std::size_t close = m_statements.closing(open);
    const bool isAll = m_statements.closing(body) == last.last && m_statements.next(last.last + 1) == close;
    const bool isFollowed = last.last + 1 < close; // by a comment or an #endif

    if (!isAll || isFollowed || !isWorthIt(body) || !canComeOut(body, true)) {
        return std::nullopt;
    }

    const std::size_t end = m_statements.closing(head);
    const std::string condition = m_text.substr(m_tokens[head].end(), m_tokens[end].begin - m_tokens[head].end());
    const std::string opposite = Condition(condition).opposite();
    const bool isNoted = body + 1 < last.last && m_tokens[body + 1].kind == TokenKind::Comment && !m_tokens[body + 1].startsLine;

    if (opposite.empty() || isNoted || body != end + 1) {
        return std::nullopt;
    }

    // What a comment above says is about what is done, so it goes there.
    std::size_t first = last.begin;

    while (first > open + 1 && m_tokens[first - 1].kind == TokenKind::Comment && m_tokens[first - 1].startsLine) {
        --first;
    }

    const std::string note = m_text.substr(m_tokens[first].begin, m_tokens[last.begin].begin - m_tokens[first].begin);
    const std::string jump = kind == Around::Loop ? "continue" : "return";
    return m_text.substr(0, m_tokens[first].begin) + "if (" + opposite + ") {\n" + jump + ";\n}\n\n" + note + inside(body) +
           m_text.substr(m_tokens[last.last].end());
}

Guards::Around Guards::around(std::size_t open) const
{
    if (open == 0) {
        return Around::Other;
    }

    std::size_t at = open - 1;

    while (at > 0 && isAny(m_tokens[at], {"const", "noexcept", "override", "final", "mutable"})) {
        --at;
    }

    if (m_tokens[at].is("do")) {
        return Around::Loop;
    }

    if (!m_tokens[at].is(")")) {
        return Around::Other;
    }

    const std::size_t paren = opening(at);

    if (paren == 0 || paren >= m_tokens.size()) {
        return Around::Other;
    }

    const Token &name = m_tokens[paren - 1];

    if (isAny(name, {"for", "while"})) {
        return Around::Loop;
    }

    const bool isMacro = name.isWord() && name.text != "TEST_CASE" &&
                         std::none_of(name.text.begin(), name.text.end(), [](unsigned char c) { return std::islower(c); });
    const bool isOther = isMacro || isAny(name, {"if", "constexpr", "switch", "catch", "main", "noexcept"});

    if (isOther || !(name.isWord() || name.is("]"))) {
        return Around::Other;
    }

    // A coroutine doesn't return.
    const auto begin = m_tokens.begin();
    const bool isCoroutine = std::any_of(begin + std::ptrdiff_t(open), begin + std::ptrdiff_t(m_statements.closing(open)),
                                         [](const Token &token) { return isAny(token, {"co_await", "co_return", "co_yield"}); });
    return isCoroutine ? Around::Other : Around::Function;
}

bool Guards::endsWithJump(std::size_t open) const
{
    const std::vector<Statement> all = m_statements.statementsIn(open);
    return !all.empty() && isAny(m_tokens[all.back().begin], {"return", "throw", "break", "continue"});
}

// Short and flat is easier to read as it is.
bool Guards::isWorthIt(std::size_t open) const
{
    const std::string body = inside(open);
    const std::vector<Statement> all = m_statements.statementsIn(open);
    const bool isDeep = std::any_of(all.begin(), all.end(), [&](const Statement &one) {
        return isAny(m_tokens[one.begin], {"if", "for", "while", "do", "switch", "try"});
    });
    return isDeep || std::size_t(std::count(body.begin(), body.end(), '\n')) + 1 > kMostLines;
}

// Not "if constexpr", and no variable in its head
bool Guards::isPlainIf(std::size_t at) const
{
    const std::size_t open = m_statements.next(at + 1);

    if (!m_tokens[at].is("if") || open >= m_tokens.size() || !m_tokens[open].is("(")) {
        return false;
    }

    const std::size_t close = m_statements.closing(open);
    const std::size_t body = m_statements.bodyOf(at);

    for (std::size_t i = open + 1; i < close; ++i) {
        if (isAny(m_tokens[i], {"(", "{", "["})) {
            i = m_statements.closing(i);
        } else if (isAny(m_tokens[i], {"=", ";"})) {
            return false;
        }
    }

    return body < m_tokens.size() && m_tokens[body].is("{");
}

// Whether the variables of a block can live in the one around it: nothing there has their names, or lives on with them.
bool Guards::canComeOut(std::size_t block, bool isLast) const
{
    std::set<std::string_view> names;

    for (const Statement &one : m_statements.statementsIn(block)) {
        names.merge(m_statements.declared(one.begin));

        if (isAny(m_tokens[one.begin], {"using", "struct", "class", "enum", "typedef", "namespace"})) {
            return false;
        }
    }

    if (names.empty()) {
        return true;
    }

    const std::size_t begin = beginOfFunction(block);
    const bool isTaken = std::any_of(m_tokens.begin() + std::ptrdiff_t(begin), m_tokens.begin() + std::ptrdiff_t(block),
                                     [&](const Token &token) { return token.isWord() && names.count(token.text); });
    return isLast && !isTaken;
}

// Where the parameters begin of the function or lambda around it
std::size_t Guards::beginOfFunction(std::size_t at) const
{
    int depth = 0;

    for (std::size_t i = at; i-- > 0;) {
        depth += m_tokens[i].is("}") ? 1 : m_tokens[i].is("{") ? -1 : 0;

        if (depth >= 0) {
            continue;
        }

        depth = 0;

        if (around(i) == Around::Function) {
            std::size_t close = i;

            while (!m_tokens[close].is(")")) {
                --close;
            }

            return opening(close);
        }
    }

    return 0;
}

std::size_t Guards::opening(std::size_t close) const
{
    int depth = 0;

    for (std::size_t i = close + 1; i-- > 0;) {
        depth += isAny(m_tokens[i], {")", "}", "]"}) ? 1 : isAny(m_tokens[i], {"(", "{", "["}) ? -1 : 0;

        if (depth == 0) {
            return i;
        }
    }

    return m_tokens.size();
}

std::string Guards::inside(std::size_t open) const
{
    const std::size_t begin = m_tokens[open].end();
    const std::string body = m_text.substr(begin, m_tokens[m_statements.closing(open)].begin - begin);
    const std::size_t first = body.find_first_not_of(" \n");
    return first == std::string::npos ? std::string() : body.substr(first, body.find_last_not_of(" \n") + 1 - first);
}

} // namespace conventions
