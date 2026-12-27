#include "Spacing.h"

#include <algorithm>

namespace conventions {

namespace {

bool isAny(const Token &token, std::initializer_list<std::string_view> all)
{
    return token.isCode() && std::find(all.begin(), all.end(), token.text) != all.end();
}

} // namespace

Spacing::Spacing(const std::string &text) : m_text(text), m_statements(text), m_tokens(m_statements.tokens())
{
    find();
}

std::string Spacing::added(const std::string &text)
{
    const Spacing spacing(text);
    std::string out;
    std::size_t done = 0;

    for (const std::size_t line : spacing.m_lines) {
        out += text.substr(done, line - done) + "\n";
        done = line;
    }

    return out + text.substr(done);
}

void Spacing::find()
{
    for (std::size_t i = 0; i < m_tokens.size(); ++i) {
        if (!m_tokens[i].startsLine || !startsBraced(i)) {
            continue;
        }

        const std::size_t before = codeBefore(i);

        if (before < m_tokens.size() && isAny(m_tokens[before], {";", "}"})) {
            separate(i);
        }

        const std::size_t last = m_tokens[i].is("{") ? m_statements.closing(i) : m_statements.endOfStatement(i);
        const std::size_t after = m_statements.next(last + 1);

        if (after < m_tokens.size() && !m_statements.isCut(i, last) && isDeclaration(after)) {
            separate(after);
        }
    }
}

bool Spacing::startsBraced(std::size_t at) const
{
    if (isAny(m_tokens[at], {"if", "for", "while", "do"})) {
        const std::size_t body = m_statements.bodyOf(at); // none for the end of do {...} while (...);
        return body < m_tokens.size() && m_tokens[body].is("{");
    }

    if (m_tokens[at].is("{")) { // a block of its own
        const std::size_t before = codeBefore(at);
        return before < m_tokens.size() && m_tokens[before].is(";");
    }

    return isAny(m_tokens[at], {"switch", "try"});
}

// Type name = ..., Type name(...), auto [a, b] = ...
bool Spacing::isDeclaration(std::size_t at) const
{
    if (isAny(m_tokens[at], {"const", "constexpr", "static", "auto", "using", "struct", "class", "enum"})) {
        return true;
    }

    if (!m_tokens[at].isWord() || isAny(m_tokens[at], {"return", "throw", "delete", "goto", "case", "default", "else",
                                                       "co_return", "co_await", "co_yield", "new", "public",
                                                       "private", "protected"})) {
        return false;
    }

    std::size_t name = at + 1;
    int depth = 0;

    for (; name < m_tokens.size(); ++name) { // std::map<int, T> *
        const Token &token = m_tokens[name];
        depth += token.is("<") ? 1 : token.is(">") ? -1 : token.is(">>") ? -2 : 0;
        const bool isScope = token.is("::") || (token.isWord() && m_tokens[name - 1].is("::"));
        const bool isType = isScope || isAny(token, {"<", ">", ">>", "*", "&", "const"});

        if (depth <= 0 && !isType) {
            break;
        }

        if (isAny(token, {";", "{", "}"})) {
            return false;
        }
    }

    return name + 1 < m_tokens.size() && m_tokens[name].isWord() &&
           isAny(m_tokens[name + 1], {"=", ";", "{", "(", "[", ","});
}

std::size_t Spacing::codeBefore(std::size_t at) const
{
    while (at-- > 0) {
        if (m_tokens[at].isCode()) {
            return at;
        }
    }

    return m_tokens.size();
}

// The comments right above it and an #if that begins there belong to it.
void Spacing::separate(std::size_t at)
{
    std::size_t first = at;

    while (first > 0) {
        const Token &above = m_tokens[first - 1];

        if (above.kind == TokenKind::Directive) {
            if (above.text.starts_with("#el")) {
                return; // the first in its branch
            }

            if (!above.text.starts_with("#if")) {
                break;
            }
        } else if (above.kind != TokenKind::Comment || !above.startsLine) {
            break;
        }

        const std::string_view between = std::string_view(m_text).substr(above.end(), m_tokens[first].begin - above.end());

        if (std::count(between.begin(), between.end(), '\n') > 1) {
            return; // an empty line is there already
        }

        --first;
    }

    const std::size_t line = m_text.rfind('\n', m_tokens[first].begin);

    if (line == std::string::npos || !m_tokens[first].startsLine || (line > 0 && m_text[line - 1] == '\n')) {
        return;
    }

    m_lines.insert(line + 1);
}

} // namespace conventions
