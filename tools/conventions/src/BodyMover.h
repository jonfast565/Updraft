#pragma once
#include "Token.h"

#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace conventions {

// Takes the longer function bodies out of a class, for its source file.
class BodyMover {
public:
    // `types`: names that mean something of the class's own, or of the one it comes from
    BodyMover(const std::string &type, const std::string &name, const std::set<std::string> &types);

    const std::string &header() const { return m_header; }
    const std::vector<std::string> &bodies() const { return m_bodies; }

private:
    static constexpr std::size_t kMostLines = 5;

    struct Function {
        std::size_t first = 0; // its tokens
        std::size_t name = 0;
        std::size_t open = 0; // of its parameters
        std::size_t close = 0;
        std::size_t endOfHead = 0; // the last before the body or the ":" of a constructor
        std::size_t body = 0;
        std::size_t end = 0;
    };

    std::size_t openOfClass() const;
    std::size_t endOfMember(std::size_t at, Function *function) const;
    std::size_t bodyBehind(std::size_t at) const;
    std::size_t closing(std::size_t open) const;
    std::size_t next(std::size_t at) const;
    std::size_t skipMacros(std::size_t at) const;
    bool isMovable(const Function &function) const;
    std::size_t linesOf(const Function &function) const;
    std::string definition(const Function &function) const;
    std::string parameters(const Function &function) const;

    const std::string &m_text;
    std::string m_name;
    std::set<std::string> m_types;
    std::vector<Token> m_tokens;
    std::string m_header;
    std::vector<std::string> m_bodies;
};

} // namespace conventions
