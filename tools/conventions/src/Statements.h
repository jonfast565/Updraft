#pragma once
#include "Token.h"

#include <string>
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
    bool isCut(std::size_t begin, std::size_t end) const; // by an #if or its like

private:
    std::vector<Token> m_tokens;
};

} // namespace conventions
