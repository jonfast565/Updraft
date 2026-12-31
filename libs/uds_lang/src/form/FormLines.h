// +--------------------------------------------------------------------------------------------------+
// | File:        FormLines.h                                                                         |
// | Description: The lines of a script and the variables in them: which there are, and how one is    |
// |              declared, renamed or taken away.                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "LineDraft.h"
#include "ScriptLine.h"

#include <string>
#include <string_view>
#include <vector>

namespace updraft::uds
{

// The lines of a script and the variables in them: which there are, and how one is declared, renamed or taken away.
class FormLines
{
public:
    explicit FormLines(std::string_view script);

    const std::vector<ScriptLine>& all() const { return m_lines; }

    const ScriptLine& at(int line) const { return m_lines[std::size_t(line) - 1]; } // from 1

    int count() const { return int(m_lines.size()); }

    std::string programName() const;
    std::string shown(const std::string& text) const;

    bool declared(const std::string& variable) const;
    std::string freeVariable(const std::string& kind) const;
    void declare(const std::string& variable, LineDraft* d) const;
    void undeclare(const std::string& variable, LineDraft* d) const; // when nothing else uses it
    void rename(const std::string& from, const std::string& to, LineDraft* d) const;

private:
    void parse();
    std::string header(const char* command) const; // its value, as written
    std::string filledIn(std::string text) const;  // once: what comes in may have more to fill in
    // Adds the line once for each time it declares the variable; false: can't tell, or something else declares it.
    bool declarationsAt(int number, const std::string& variable, const LineDraft& d,
                        std::vector<int>* declarations) const;
    static std::string otherVariables(const ScriptLine& declaration, const std::string& variable);

    std::vector<ScriptLine> m_lines;
};

} // namespace updraft::uds
