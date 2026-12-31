// +--------------------------------------------------------------------------------------------------+
// | File:        CodeBlock.h                                                                         |
// | Description: The instructions of the section or function being read, with its labels.            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../Line.h"
#include "ScriptUnit.h"
#include "updraft/base/Json.h"
#include "updraft/uds/Instr.h"

#include <cstddef>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace updraft::uds
{

// The instructions of the section or function being read, with its labels. Jumps to a label are filled in when it ends.
class CodeBlock
{
public:
    // A jump, or an argument (`arg`), that waits for its label.
    struct Fixup
    {
        int instr;
        int arg;
        std::string label;
        int line;
        int file;
        int col;
    };

    static Instr instr(const char* name, int target = -1);
    static Instr jumpIfFalse(base::Json cond);

    int next() const { return int(m_code.size()); }

    const std::vector<Instr>& code() const { return m_code; }

    int add(Instr i); // its place
    int add(Instr i, const Line& l);
    void patch(int idx, int target);
    bool label(const std::string& name); // here; false: there is one of this name

    void wait(Fixup f) { m_fixups.push_back(std::move(f)); }

    void resolve(ScriptUnit& unit); // all labels are known
    void clear();

private:
    std::vector<Instr> m_code;
    std::map<std::string, int> m_labels;
    std::vector<Fixup> m_fixups;
};

} // namespace updraft::uds
