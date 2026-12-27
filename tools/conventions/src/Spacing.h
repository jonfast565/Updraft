#pragma once
#include "Statements.h"

#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace conventions {

// Puts an empty line before and after every statement with braces, but none at the edges of the block around it. Variables
// that only this statement uses stand right above it. Expects code that is laid out already.
class Spacing {
public:
    static std::string spaced(const std::string &text);

private:
    struct Statement {
        std::size_t begin;
        std::size_t last;
        bool isFirst; // in its block or behind a label
    };

    explicit Spacing(const std::string &text);
    void findBlocks();
    bool isCode(std::size_t open) const;
    void spaceBlock(std::size_t open);
    std::vector<Statement> statementsIn(std::size_t open) const;
    std::size_t endOf(std::size_t at) const;
    std::size_t endOfLabel(std::size_t at) const;
    bool isBraced(std::size_t at) const;
    bool isMacroBlock(std::size_t at) const;
    std::size_t firstOfUnit(const std::vector<Statement> &all, std::size_t at, std::size_t close) const;
    std::set<std::string_view> declared(std::size_t at) const;
    bool isUsed(const std::set<std::string_view> &names, std::size_t begin, std::size_t end) const;
    void separate(std::size_t at);
    void join(std::size_t at);
    std::size_t linesAbove(std::size_t at) const;

    const std::string &m_text;
    Statements m_statements;
    const std::vector<Token> &m_tokens;
    std::map<std::size_t, bool> m_lines; // where a line begins: whether an empty one comes before it, or the one there goes
};

} // namespace conventions
