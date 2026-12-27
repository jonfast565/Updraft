#pragma once
#include "Statements.h"

#include <optional>
#include <string>
#include <vector>

namespace conventions {

// Turns the simple cases around: an if about all the rest of a function or a loop becomes an early return or continue, and
// what is in an else after a return comes out of it. What isn't sure to do the same stays as it is.
class Guards {
public:
    static std::string first(const std::string &text);

private:
    static constexpr std::size_t kMostLines = 5; // of an if that may stay about the rest

    enum class Around { Other, Loop, Function };

    explicit Guards(const std::string &text);
    std::optional<std::string> changed() const;
    std::optional<std::string> withoutElse(const std::vector<Statement> &all, std::size_t at) const;
    std::optional<std::string> withGuard(std::size_t open, const Statement &last) const;
    Around around(std::size_t open) const;
    bool endsWithJump(std::size_t open) const;
    bool isWorthIt(std::size_t open) const;
    bool isPlainIf(std::size_t at) const;
    bool canComeOut(std::size_t block, bool isLast) const;
    std::size_t beginOfFunction(std::size_t at) const;
    std::size_t opening(std::size_t close) const;
    std::string inside(std::size_t open) const;

    const std::string &m_text;
    Statements m_statements;
    const std::vector<Token> &m_tokens;
};

} // namespace conventions
