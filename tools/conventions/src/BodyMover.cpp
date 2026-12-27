#include "BodyMover.h"

#include "TokenReader.h"

#include <algorithm>

namespace conventions {

namespace {

bool isAny(const Token &token, std::initializer_list<std::string_view> all)
{
    return token.isCode() && std::find(all.begin(), all.end(), token.text) != all.end();
}

} // namespace

BodyMover::BodyMover(const std::string &type, const std::string &name, const std::set<std::string> &types)
    : m_text(type), m_name(name), m_types(types), m_tokens(TokenReader::read(type))
{
    const std::size_t open = openOfClass();
    const std::size_t close = closing(open);
    std::size_t done = 0;

    for (std::size_t i = next(open + 1); i < close;) {
        Function function;
        const std::size_t end = endOfMember(i, &function);

        if (function.body > 0 && isMovable(function)) {
            m_bodies.push_back(definition(function));
            m_header += m_text.substr(done, m_tokens[function.endOfHead].end() - done) + ";";
            done = m_tokens[function.endOfHead].end();
            const std::size_t behind = m_tokens[function.endOfHead + 1].kind == TokenKind::Comment ? 1 : 0;

            if (behind > 0) { // void again() // the agent stops and starts
                m_header += " " + std::string(m_tokens[function.endOfHead + 1].text);
            }

            done = m_tokens[function.end].end();
        }

        i = next(end + 1);
    }

    m_header += m_text.substr(done);
}

std::size_t BodyMover::openOfClass() const
{
    std::size_t i = 0;

    while (i < m_tokens.size() && !m_tokens[i].is("{")) {
        ++i;
    }

    return i;
}

// The last token of the member that begins here. A function with a body is told about in `function`.
std::size_t BodyMover::endOfMember(std::size_t at, Function *function) const
{
    if (isAny(m_tokens[at], {"public", "private", "protected", "signals", "Q_SIGNALS"})) {
        while (at < m_tokens.size() && !m_tokens[at].is(":")) {
            ++at;
        }

        return at;
    }

    const std::size_t first = skipMacros(at);

    if (first != at) {
        return first - 1;
    }

    function->first = at;

    for (std::size_t i = at; i < m_tokens.size(); i = next(i + 1)) {
        if (m_tokens[i].is(";")) {
            return i;
        }

        if (m_tokens[i].is("{") || m_tokens[i].is("[")) {
            i = closing(i);
            continue;
        }

        if (!m_tokens[i].is("(") || function->open > 0) {
            continue;
        }

        const std::size_t before = i - 1;
        const bool isCallOperator = m_tokens[before].is("operator");

        if (isCallOperator) {
            i = next(closing(i) + 1);
        }

        function->name = before;
        function->open = i;
        function->close = closing(i);
        const std::size_t body = bodyBehind(function->close);

        if (body == 0) {
            i = function->close;
            continue;
        }

        function->body = body;
        function->end = closing(body);
        function->endOfHead = function->close;

        for (std::size_t j = next(function->close + 1); j < body && !m_tokens[j].is(":"); j = next(j + 1)) {
            function->endOfHead = j;
        }

        return function->end;
    }

    return m_tokens.size();
}

// Behind the parameters: const noexcept override -> T, or : a(b), c{d}. 0 when there is no body.
std::size_t BodyMover::bodyBehind(std::size_t at) const
{
    bool isList = false;

    for (std::size_t i = next(at + 1); i < m_tokens.size(); i = next(i + 1)) {
        if (isAny(m_tokens[i], {";", "=", "}"})) {
            return 0;
        }

        isList = isList || m_tokens[i].is(":");
        const bool isValue = isList && m_tokens[i].is("{") && (m_tokens[i - 1].isWord() || m_tokens[i - 1].is(">"));

        if (m_tokens[i].is("{") && !isValue) {
            return i;
        }

        if (m_tokens[i].is("(") || isValue) {
            i = closing(i);
        }
    }

    return 0;
}

std::size_t BodyMover::closing(std::size_t open) const
{
    int depth = 0;

    for (std::size_t i = open; i < m_tokens.size(); ++i) {
        depth += isAny(m_tokens[i], {"(", "{", "["}) ? 1 : isAny(m_tokens[i], {")", "}", "]"}) ? -1 : 0;

        if (depth == 0) {
            return i;
        }
    }

    return m_tokens.size();
}

std::size_t BodyMover::next(std::size_t at) const
{
    while (at < m_tokens.size() && !m_tokens[at].isCode()) {
        ++at;
    }

    return at;
}

// Q_OBJECT and Q_PROPERTY(...) have no ";" behind them.
std::size_t BodyMover::skipMacros(std::size_t at) const
{
    const std::string_view text = m_tokens[at].text;
    const bool isMacro = (text.starts_with("Q_") || text.starts_with("QML_")) && text != "Q_INVOKABLE";

    if (!isMacro) {
        return at;
    }

    const std::size_t after = next(at + 1);
    return after < m_tokens.size() && m_tokens[after].is("(") ? closing(after) + 1 : at + 1;
}

bool BodyMover::isMovable(const Function &function) const
{
    for (std::size_t i = function.first; i < function.open; ++i) {
        if (isAny(m_tokens[i], {"template", "friend", "constexpr", "consteval", "auto", "requires", "struct", "class", "enum"})) {
            return false;
        }
    }

    // What an #if cuts out of the head would have to be cut out twice.
    const auto begin = m_tokens.begin();
    const bool isCut = std::any_of(begin + std::ptrdiff_t(function.first), begin + std::ptrdiff_t(function.body),
                                   [](const Token &token) { return token.kind == TokenKind::Directive; });
    int depth = 0;

    for (std::size_t i = 0; i < function.first; ++i) {
        const bool isDirective = m_tokens[i].kind == TokenKind::Directive;
        depth += isDirective && m_tokens[i].text.starts_with("#if") ? 1 : 0;
        depth -= isDirective && m_tokens[i].text.starts_with("#endif") ? 1 : 0;
    }

    return !isCut && depth == 0 && linesOf(function) > kMostLines;
}

std::size_t BodyMover::linesOf(const Function &function) const
{
    const std::size_t begin = m_tokens[function.body].end();
    const std::string_view body = std::string_view(m_text).substr(begin, m_tokens[function.end].begin - begin);
    std::size_t lines = 0;
    std::size_t at = 0;

    while (at < body.size()) {
        const std::size_t end = std::min(body.find('\n', at), body.size());
        lines += body.substr(at, end - at).find_first_not_of(" \t") != std::string_view::npos ? 1 : 0;
        at = end + 1;
    }

    return lines;
}

std::string BodyMover::definition(const Function &function) const
{
    std::string out;
    std::size_t name = function.name;

    if (m_tokens[name - 1].is("~")) {
        --name;
    }

    for (std::size_t i = function.first; i < function.name; ++i) { // operator bool, operator==
        name = m_tokens[i].is("operator") ? i : name;
    }

    for (std::size_t i = function.first; i < name; ++i) {
        const bool isOnlyInside = isAny(m_tokens[i], {"static", "virtual", "explicit", "inline", "Q_INVOKABLE"});

        if (isOnlyInside || !m_tokens[i].isCode()) {
            continue;
        }

        if (m_tokens[i].is("[") && m_tokens[i + 1].is("[")) { // [[nodiscard]]
            i = closing(i);
            continue;
        }

        const bool isOwn = m_tokens[i].isWord() && m_types.count(std::string(m_tokens[i].text)) &&
                           (i == 0 || !m_tokens[i - 1].is("::"));
        out += (isOwn ? m_name + "::" : "") + std::string(m_tokens[i].text);
        out += m_tokens[i].is("::") || m_tokens[i + 1].is("::") ? "" : " ";
    }

    out += m_name + "::" + m_text.substr(m_tokens[name].begin, m_tokens[function.open].begin - m_tokens[name].begin);
    out += parameters(function);

    for (std::size_t i = function.close + 1; i <= function.endOfHead; ++i) {
        const bool isOnlyInside = isAny(m_tokens[i], {"override", "final"});
        out += isOnlyInside || !m_tokens[i].isCode() ? "" : " " + std::string(m_tokens[i].text);
    }

    const std::size_t behind = next(function.endOfHead + 1);
    return out + "\n" + m_text.substr(m_tokens[behind].begin, m_tokens[function.end].end() - m_tokens[behind].begin);
}

// Without their default values
std::string BodyMover::parameters(const Function &function) const
{
    std::string out;
    std::size_t done = m_tokens[function.open].begin;
    int angles = 0;

    for (std::size_t i = function.open + 1; i < function.close; ++i) {
        if (isAny(m_tokens[i], {"(", "{", "["})) {
            i = closing(i);
            continue;
        }

        angles += m_tokens[i].is("<") ? 1 : m_tokens[i].is(">") ? -1 : m_tokens[i].is(">>") ? -2 : 0;

        if (!m_tokens[i].is("=") || angles > 0) {
            continue;
        }

        out += m_text.substr(done, m_tokens[i - 1].end() - done);
        int inner = 0;

        for (++i; i < function.close && !(m_tokens[i].is(",") && inner <= 0); ++i) {
            if (isAny(m_tokens[i], {"(", "{", "["})) {
                i = closing(i);
                continue;
            }

            inner += m_tokens[i].is("<") ? 1 : m_tokens[i].is(">") ? -1 : 0;
        }

        done = m_tokens[i].begin;
    }

    return out + m_text.substr(done, m_tokens[function.close].end() - done);
}

} // namespace conventions
