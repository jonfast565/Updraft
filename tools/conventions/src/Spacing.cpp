#include "Spacing.h"

#include <algorithm>
#include <cctype>

namespace conventions {

namespace {

bool isAny(const Token &token, std::initializer_list<std::string_view> all)
{
    return token.isCode() && std::find(all.begin(), all.end(), token.text) != all.end();
}

} // namespace

Spacing::Spacing(const std::string &text) : m_text(text), m_statements(text), m_tokens(m_statements.tokens())
{
    findBlocks();
}

std::string Spacing::spaced(const std::string &text)
{
    const Spacing spacing(text);
    std::string out;
    std::size_t done = 0;

    for (const auto &[line, isApart] : spacing.m_lines) {
        out += text.substr(done, line - done);
        done = line;

        if (isApart) {
            out += "\n";
        } else {
            out.pop_back();
        }
    }

    return out + text.substr(done);
}

// The blocks that have a statement with braces in them
void Spacing::findBlocks()
{
    std::vector<std::size_t> open;
    std::set<std::size_t> found;

    for (std::size_t i = 0; i < m_tokens.size(); ++i) {
        if (m_tokens[i].startsLine && !open.empty() && isBraced(i) && isCode(open.back())) {
            found.insert(open.back());
        }

        if (m_tokens[i].is("{")) {
            open.push_back(i);
        } else if (m_tokens[i].is("}") && !open.empty()) {
            open.pop_back();
        }
    }

    for (const std::size_t block : found) {
        spaceBlock(block);
    }
}

// Not the body of a class or a namespace: A() {...} is a constructor there.
bool Spacing::isCode(std::size_t open) const
{
    for (std::size_t i = open; i-- > 0 && !isAny(m_tokens[i], {";", "{", "}", ")"});) {
        if (isAny(m_tokens[i], {"class", "struct", "union", "namespace"})) {
            return false;
        }
    }

    return true;
}

void Spacing::spaceBlock(std::size_t open)
{
    const std::vector<Statement> all = statementsIn(open);
    const std::size_t close = m_statements.closing(open);

    for (std::size_t i = 0; i < all.size(); ++i) {
        if (!isBraced(all[i].begin)) {
            continue;
        }

        const std::size_t first = firstOfUnit(all, i, close);

        for (std::size_t j = first + 1; j <= i; ++j) {
            join(all[j].begin);
        }

        if (!all[first].isFirst) {
            separate(all[first].begin);
        }

        if (i + 1 < all.size() && !all[i + 1].isFirst) {
            separate(all[i + 1].begin);
        }
    }
}

std::vector<Spacing::Statement> Spacing::statementsIn(std::size_t open) const
{
    std::vector<Statement> all;
    const std::size_t close = m_statements.closing(open);
    bool isFirst = true;

    for (std::size_t i = m_statements.next(open + 1); i < close;) {
        const std::size_t label = endOfLabel(i);

        if (label < close) {
            i = m_statements.next(label + 1);
            isFirst = true;
            continue;
        }

        const std::size_t last = std::min(endOf(i), close - 1);
        all.push_back({i, last, isFirst});
        isFirst = false;
        i = m_statements.next(last + 1);
    }

    return all;
}

std::size_t Spacing::endOf(std::size_t at) const
{
    if (m_tokens[at].is("{")) {
        return m_statements.closing(at);
    }

    if (isMacroBlock(at)) {
        return m_statements.closing(m_statements.next(m_statements.closing(m_statements.next(at + 1)) + 1));
    }

    return m_statements.endOfStatement(at);
}

// case Kind::Open: or done:
std::size_t Spacing::endOfLabel(std::size_t at) const
{
    const std::size_t after = m_statements.next(at + 1);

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

bool Spacing::isBraced(std::size_t at) const
{
    if (isAny(m_tokens[at], {"if", "for", "while", "do"})) {
        const std::size_t body = m_statements.bodyOf(at); // none for the end of do {...} while (...);
        return body < m_tokens.size() && m_tokens[body].is("{");
    }

    return isAny(m_tokens[at], {"switch", "try", "{"}) || isMacroBlock(at);
}

// SUBCASE("why") {...}
bool Spacing::isMacroBlock(std::size_t at) const
{
    const std::size_t open = m_statements.next(at + 1);
    const bool isCall = m_tokens[at].isWord() && open < m_tokens.size() && m_tokens[open].is("(");

    const bool isMacro = std::none_of(m_tokens[at].text.begin(), m_tokens[at].text.end(),
                                      [](unsigned char c) { return std::islower(c); });
    if (!isCall || !isMacro) { // Agent() {...} in a class is its constructor
        return false;
    }

    const std::size_t body = m_statements.next(m_statements.closing(open) + 1);
    return body < m_tokens.size() && m_tokens[body].is("{");
}

// The variables right above that nothing after the statement uses belong to it.
std::size_t Spacing::firstOfUnit(const std::vector<Statement> &all, std::size_t at, std::size_t close) const
{
    std::size_t first = at;

    while (first > 0 && !all[first].isFirst) {
        const Statement &above = all[first - 1];
        const std::set<std::string_view> names = declared(above.begin);
        const bool isForIt = !names.empty() && isUsed(names, all[first].begin, all[at].last + 1) &&
                             !isUsed(names, all[at].last + 1, close);

        if (!isForIt || m_statements.isCut(above.begin, all[first].begin)) {
            break;
        }

        --first;
    }

    return first;
}

// The variables a statement declares: const std::map<int, T> *a = ..., b; or auto [a, b] = ...
std::set<std::string_view> Spacing::declared(std::size_t at) const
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
            i = m_statements.closing(i);
        } else if (m_tokens[i].is(",") && i + 1 < m_tokens.size() && m_tokens[i + 1].isWord()) {
            names.insert(m_tokens[i + 1].text);
        }
    }

    return names;
}

bool Spacing::isUsed(const std::set<std::string_view> &names, std::size_t begin, std::size_t end) const
{
    for (std::size_t i = begin; i < std::min(end, m_tokens.size()); ++i) {
        const bool isMember = i > 0 && isAny(m_tokens[i - 1], {".", "->", "::"});

        if (m_tokens[i].isWord() && !isMember && names.count(m_tokens[i].text)) {
            return true;
        }

        // What an #if or a macro says is not read word by word.
        const bool isDirective = m_tokens[i].kind == TokenKind::Directive;

        if (isDirective && std::any_of(names.begin(), names.end(), [&](std::string_view name) {
                return m_tokens[i].text.find(name) != std::string_view::npos;
            })) {
            return true;
        }
    }

    return false;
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

        if (linesAbove(first) > 1) {
            return; // an empty line is there already
        }

        --first;
    }

    if (m_tokens[first].startsLine && linesAbove(first) == 1) {
        m_lines[m_text.rfind('\n', m_tokens[first].begin) + 1] = true;
    }
}

// Takes the empty line above away.
void Spacing::join(std::size_t at)
{
    const bool isNoted = m_tokens[at - 1].kind == TokenKind::Comment && m_tokens[at - 1].startsLine;

    if (m_tokens[at].startsLine && !isNoted && linesAbove(at) == 2) {
        m_lines[m_text.rfind('\n', m_tokens[at].begin) + 1] = false;
    }
}

std::size_t Spacing::linesAbove(std::size_t at) const
{
    if (at == 0) {
        return 0;
    }

    const std::size_t end = m_tokens[at - 1].end();
    const std::string_view between = std::string_view(m_text).substr(end, m_tokens[at].begin - end);
    return std::size_t(std::count(between.begin(), between.end(), '\n'));
}

} // namespace conventions
