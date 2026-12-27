#pragma once
#include "Statements.h"

#include <set>
#include <string>

namespace conventions {

// Puts an empty line before a statement with braces, unless it is the first in its block, and between it and
// declarations that follow. Expects code that is laid out already.
class Spacing {
public:
    static std::string added(const std::string &text);

private:
    explicit Spacing(const std::string &text);
    void find();
    bool startsBraced(std::size_t at) const;
    bool isDeclaration(std::size_t at) const;
    std::size_t codeBefore(std::size_t at) const;
    void separate(std::size_t at);

    const std::string &m_text;
    Statements m_statements;
    const std::vector<Token> &m_tokens;
    std::set<std::size_t> m_lines; // where a line begins that gets an empty one before it
};

} // namespace conventions
