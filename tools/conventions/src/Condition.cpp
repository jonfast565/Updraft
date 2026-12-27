#include "Condition.h"

#include "TokenReader.h"

#include <algorithm>

namespace conventions {

namespace {

bool isAny(const Token &token, std::initializer_list<std::string_view> all)
{
    return token.isCode() && std::find(all.begin(), all.end(), token.text) != all.end();
}

} // namespace

Condition::Condition(const std::string &text) : m_text(text), m_tokens(TokenReader::read(text)) {}

std::string Condition::opposite() const
{
    const Part whole{0, m_tokens.size()};
    const bool isOdd = std::any_of(m_tokens.begin(), m_tokens.end(), [](const Token &token) {
        return !token.isCode() || isAny(token, {"and", "or", "not", "co_await"});
    });

    if (m_tokens.empty() || isOdd || has(whole, {"=", ";", "?", ","})) {
        return {};
    }

    const bool isAll = has(whole, {"&&"});
    const bool isOne = has(whole, {"||"});

    if (isAll && isOne) {
        return {};
    }

    std::string out;

    for (const Part &part : partsAt(isAll ? "&&" : "||")) {
        const std::string other = oppositeOf(part);

        if (other.empty()) {
            return {};
        }

        out += (out.empty() ? "" : isAll ? " || " : " && ") + other;
    }

    return out;
}

std::vector<Condition::Part> Condition::partsAt(std::string_view separator) const
{
    std::vector<Part> parts;
    std::size_t begin = 0;

    for (std::size_t i = 0; i < m_tokens.size(); ++i) {
        if (isAny(m_tokens[i], {"(", "{", "["})) {
            i = closing(i);
        } else if (m_tokens[i].is(separator)) {
            parts.push_back({begin, i});
            begin = i + 1;
        }
    }

    parts.push_back({begin, m_tokens.size()});
    return parts;
}

std::string Condition::oppositeOf(const Part &part) const
{
    if (part.begin >= part.end) {
        return {};
    }

    const Part rest{part.begin + 1, part.end};

    if (m_tokens[part.begin].is("!")) {
        const bool isGroup = rest.begin < rest.end && m_tokens[rest.begin].is("(") && closing(rest.begin) + 1 == rest.end;
        return isGroup || isPlain(rest) ? textOf(rest) : std::string();
    }

    if (isPlain(part)) {
        return "!" + textOf(part);
    }

    for (std::size_t i = part.begin; i < part.end; ++i) {
        if (isAny(m_tokens[i], {"(", "{", "["})) {
            i = closing(i);
            continue;
        }

        if (!isAny(m_tokens[i], {"==", "!="})) {
            continue;
        }

        const Part left{part.begin, i};
        const Part right{i + 1, part.end};
        const bool isSimple = !has(left, {"<", ">", "<=", ">=", "&", "|", "^", "!", "<=>", "<<", ">>"}) &&
                              !has(right, {"<", ">", "<=", ">=", "&", "|", "^", "==", "!=", "<=>", "<<", ">>"});
        const std::string sign = m_tokens[i].is("==") ? " != " : " == ";
        return isSimple ? textOf(left) + sign + textOf(right) : std::string();
    }

    return {};
}

std::string Condition::textOf(const Part &part) const
{
    if (part.begin >= part.end) {
        return {};
    }

    const std::size_t begin = m_tokens[part.begin].begin;
    return m_text.substr(begin, m_tokens[part.end - 1].end() - begin);
}

// a.b->c(d)[e]: "!" in front of it means all of it.
bool Condition::isPlain(const Part &part) const
{
    if (part.begin >= part.end) {
        return false;
    }

    for (std::size_t i = part.begin; i < part.end; ++i) {
        if (isAny(m_tokens[i], {"(", "{", "["})) {
            i = closing(i);
        } else if (!m_tokens[i].isWord() && !isAny(m_tokens[i], {".", "->", "::"})) {
            return false;
        }
    }

    return m_tokens[part.begin].isWord() || isAny(m_tokens[part.begin], {"::", "("});
}

bool Condition::has(const Part &part, std::initializer_list<std::string_view> symbols) const
{
    for (std::size_t i = part.begin; i < part.end; ++i) {
        if (isAny(m_tokens[i], {"(", "{", "["})) {
            i = closing(i);
        } else if (isAny(m_tokens[i], symbols)) {
            return true;
        }
    }

    return false;
}

std::size_t Condition::closing(std::size_t open) const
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

} // namespace conventions
