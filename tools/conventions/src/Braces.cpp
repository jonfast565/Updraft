#include "Braces.h"

#include <algorithm>

namespace conventions {

Braces::Braces(const std::string &text) : m_text(text), m_statements(text), m_tokens(m_statements.tokens())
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
        const std::size_t body = m_statements.bodyOf(i);
        if (body < m_tokens.size() && !m_tokens[body].is("{")) {
            wrap(body);
        }
    }
}

void Braces::wrap(std::size_t first)
{
    const std::size_t last = m_statements.endOfStatement(first);
    const std::size_t begin = m_tokens[first].begin;
    m_lines.push_back(std::size_t(std::count(m_text.begin(), m_text.begin() + std::ptrdiff_t(begin), '\n')) + 1);
    if (last >= m_tokens.size() || m_statements.isCut(first, last)) {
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

} // namespace conventions
