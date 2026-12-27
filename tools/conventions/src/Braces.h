#pragma once
#include "Token.h"

#include <string>
#include <vector>

namespace conventions {

// Puts braces around the statement after if, else, for, while and do. clang-format leaves out those before an #endif.
class Braces {
public:
    static std::string added(const std::string &text);
    static std::vector<std::size_t> missing(const std::string &text); // the lines

private:
    explicit Braces(const std::string &text);
    void find();
    void wrap(std::size_t first);
    std::size_t endOfStatement(std::size_t at) const;
    std::size_t bodyOf(std::size_t keyword) const;
    std::size_t closing(std::size_t open) const;
    std::size_t next(std::size_t at) const;
    bool isCut(std::size_t begin, std::size_t end) const;

    struct Insertion {
        std::size_t at;
        std::string text;
    };
    const std::string &m_text;
    std::vector<Token> m_tokens;
    std::vector<Insertion> m_insertions;
    std::vector<std::size_t> m_lines;
};

} // namespace conventions
