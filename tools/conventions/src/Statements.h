#pragma once
#include "Statement.h"
#include "Token.h"

#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace conventions {

// Finds where statements begin and end. The text has to outlive it.
class Statements {
public:
    explicit Statements(const std::string &text);

    const std::vector<Token> &tokens() const { return m_tokens; }
    std::size_t endOfStatement(std::size_t at) const;
    std::size_t bodyOf(std::size_t keyword) const;
    std::size_t closing(std::size_t open) const;
    std::size_t next(std::size_t at) const;
    std::vector<Statement> statementsIn(std::size_t open) const; // of a block
    std::set<std::string_view> declared(std::size_t at) const;    // the variables of a statement
    bool isMacroBlock(std::size_t at) const;                      // SUBCASE("why") {...}
    bool isCode(std::size_t open) const;                          // not the body of a class or a namespace
    bool isCut(std::size_t begin, std::size_t end) const; // by an #if or its like

private:
    std::size_t endOf(std::size_t at) const;
    std::size_t endOfLabel(std::size_t at) const;

    std::vector<Token> m_tokens;
};

} // namespace conventions
