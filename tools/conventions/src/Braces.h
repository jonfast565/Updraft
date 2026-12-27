#pragma once
#include "Statements.h"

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

    struct Insertion {
        std::size_t at;
        std::string text;
    };
    const std::string &m_text;
    Statements m_statements;
    const std::vector<Token> &m_tokens;
    std::vector<Insertion> m_insertions;
    std::vector<std::size_t> m_lines;
};

} // namespace conventions
