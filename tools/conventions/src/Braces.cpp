#include "Braces.h"

#include "TokenReader.h"

#include <algorithm>

namespace conventions {

Braces::Braces(const std::string &text) : m_text(text), m_tokens(TokenReader::read(text))
{
    find();
}

std::string Braces::added(const std::string &text)
{
    Braces braces(text);
    auto &all = braces.m_insertions;
    std::stable_sort(all.begin(), all.end(), [](const Insertion &a, const Insertion &b) { return a.at < b.at; });
    std::string out;
    std::size_t done = 0;
    for (const Insertion &insertion : all) {
        out += text.substr(done, insertion.at - done) + insertion.text;
        done = insertion.at;
    }
    return out + text.substr(done);
}

std::vector<std::size_t> Braces::missing(const std::string &text)
{
    return Braces(text).m_lines;
}

void Braces::find()
{
    for (std::size_t i = 0; i < m_tokens.size(); ++i) {
        if (!m_tokens[i].isWord()) {
            continue;
        }
        const std::size_t body = bodyOf(i);
        if (body < m_tokens.size() && !m_tokens[body].is("{")) {
            wrap(body);
        }
    }
}

void Braces::wrap(std::size_t first)
{
    const std::size_t last = endOfStatement(first);
    const std::size_t begin = m_tokens[first].begin;
    m_lines.push_back(std::size_t(std::count(m_text.begin(), m_text.begin() + std::ptrdiff_t(begin), '\n')) + 1);
    if (last >= m_tokens.size() || isCut(first, last)) {
        return;
    }
    // A comment at the end of the line stays with its statement.
    std::size_t end = m_tokens[last].end();
    const bool noted = last + 1 < m_tokens.size() && m_tokens[last + 1].kind == TokenKind::Comment &&
                       !m_tokens[last + 1].startsLine;
    if (noted) {
        end = m_tokens[last + 1].end();
    }
    m_insertions.push_back({begin, "{\n"});
    // Inner statements end first, so their brace has to come before this one.
    m_insertions.insert(m_insertions.begin(), Insertion{end, "\n}"});
}

// Where the statement after a keyword starts; past the end when `keyword` is none.
std::size_t Braces::bodyOf(std::size_t keyword) const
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

std::size_t Braces::endOfStatement(std::size_t at) const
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

std::size_t Braces::closing(std::size_t open) const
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

std::size_t Braces::next(std::size_t at) const
{
    while (at < m_tokens.size() && !m_tokens[at].isCode()) {
        ++at;
    }
    return at;
}

bool Braces::isCut(std::size_t begin, std::size_t end) const
{
    return std::any_of(m_tokens.begin() + std::ptrdiff_t(begin), m_tokens.begin() + std::ptrdiff_t(end),
                       [](const Token &token) { return token.kind == TokenKind::Directive; });
}

} // namespace conventions
