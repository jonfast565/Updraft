// +--------------------------------------------------------------------------------------------------+
// | File:        Compiler.h                                                                          |
// | Description: Compiles a setup script: goes through its lines, knows in which section or function |
// |              it is, and hands each line to the reader it is for.                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "compile/CodeBlock.h"
#include "compile/CommandReader.h"
#include "compile/FlowReader.h"
#include "compile/HeaderReader.h"
#include "compile/LineReader.h"
#include "compile/ScriptUnit.h"
#include "Line.h"
#include "updraft/uds/CompileOptions.h"
#include "updraft/uds/CompileResult.h"
#include "updraft/uds/PreprocessResult.h"
#include "Word.h"

#include <memory>
#include <set>
#include <string>
#include <vector>

namespace updraft::uds
{

// Compiles a setup script: goes through its lines, knows in which section or function it is, and hands each line to the
// reader it is for.
class Compiler : public LineReader
{
public:
    // Adds to `all` those of `found` that no other target had, too.
    static void addNew(const std::vector<Diagnostic>& found, std::set<std::string>* seen, std::vector<Diagnostic>* all);

    Compiler(const CompileOptions& o, PreprocessResult pp);

    CompileResult run();

private:
    enum class BlockKind
    {
        None,
        Section,
        Function
    };

    struct SectionUndoUse
    {
        std::string name;
        int file;
        int line;
        int col;
    };

    Compiler(std::unique_ptr<ScriptUnit> unit, const std::string& target);

    static Words tokenize(const std::string& line, std::string* error = nullptr);

    void prescan(); // function names and Var declarations
    void declareFunction(const Line& l, const Word& n);
    void declareVar(const Line& l, const Word& w, const char* invalid);
    void declareVars(const Line& l, const Words& words);
    void finish();
    void checkSectionUndo(const SectionUndoUse& u);
    void handle(const Line& l);
    // "name:" alone on a line
    bool labelDefinition(const Line& l, const Words& toks);
    // "Cmd.windows" -> "Cmd" for windows; the suffix compares ignoring case and is counted in UTF-16 units
    static std::string platformSuffix(std::string* cmd);
    void handleCommand(const Line& l, const Words& toks);
    void beginSection(const Line& l, const Words& t);
    void endSection(const Line& l);
    void beginFunction(const Line& l, const Words& t);
    void endFunction(const Line& l);
    void openBlock(BlockKind kind, const Line& l);
    void closeBlock(const Line& at);

    std::unique_ptr<ScriptUnit> m_own;
    std::vector<Line> m_lines;
    CodeBlock m_block;
    HeaderReader m_header;
    FlowReader m_flow;
    CommandReader m_commands;
    BlockKind m_blockKind = BlockKind::None;
    int m_blockLine = 0;
    int m_blockFile = 0;
    SectionIR m_section;
    int m_function = -1;
    std::set<std::string> m_sectionIds;
    std::vector<SectionUndoUse> m_undoes;
};

} // namespace updraft::uds
