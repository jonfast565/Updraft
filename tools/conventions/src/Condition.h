#pragma once
#include "Token.h"

#include <string>
#include <vector>

namespace conventions {

// What stands between the parentheses of an if, and its opposite.
class Condition {
public:
    explicit Condition(const std::string &text);

    // Empty when it would be hard to read or could mean something else: !(a < b) is not a >= b for every number.
    std::string opposite() const;

private:
    struct Part {
        std::size_t begin;
        std::size_t end;
    };

    std::vector<Part> partsAt(std::string_view separator) const;
    std::string oppositeOf(const Part &part) const;
    std::string textOf(const Part &part) const;
    bool isPlain(const Part &part) const;
    bool has(const Part &part, std::initializer_list<std::string_view> symbols) const;
    std::size_t closing(std::size_t open) const;

    const std::string &m_text;
    std::vector<Token> m_tokens;
};

} // namespace conventions
