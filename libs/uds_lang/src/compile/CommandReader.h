// +--------------------------------------------------------------------------------------------------+
// | File:        CommandReader.h                                                                     |
// | Description: The commands inside of sections and functions: checks their arguments and flags and |
// |              makes instructions of them.                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "CodeBlock.h"
#include "FlowReader.h"
#include "LineReader.h"
#include "updraft/uds/OpSpec.h"

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace updraft::uds
{

// The commands inside of sections and functions: checks their arguments and flags and makes instructions of them.
class CommandReader : public LineReader
{
public:
    CommandReader(ScriptUnit& unit, CodeBlock& block, FlowReader& flow)
        : LineReader(unit),
          m_block(block),
          m_flow(flow)
    {}

    void read(const Line& l, const Words& toks, const std::string& cmd, const std::string& lc);
    void check(const Line& l, const Words& toks, const std::string& lc); // for another system: only checked

private:
    static constexpr int kMaxInstructions = 1000000;

    struct Parsed
    {
        Words pos;
        std::map<std::string, std::vector<std::string>> flags;
        bool nofail = false;
        bool ok = true;
    };

    int put(Instr i, const Line& l); // -1: nothing is added here
    // Goto, Call, Return, Quit, Abort
    bool controlCommand(const Line& l, const Words& toks, const std::string& cmd, const std::string& lc);
    Parsed splitArgs(const Line& l, const Words& t, const OpSpec& spec);
    // False: the word at `i` is no flag of this command. Moves `i` on to the flag's value.
    bool takeFlag(const Line& l, const Words& t, const OpSpec& spec, std::size_t* i, Parsed* parsed);
    // "/name" or "/name=value" (name: a letter, then letters, digits, '_' and '-')
    static bool flagWord(const std::string& s, std::string* name, std::optional<std::string>* value);
    std::string arityText(const OpSpec& spec) const;
    void command(const Line& l, const Words& toks, const std::string& lc, bool liveCmd);
    bool argumentsFit(const Line& l, const Word& command, const OpSpec& spec, const Parsed& parsed);
    bool checkFlagValues(const Line& l, const Word& command, const Parsed& parsed);
    bool opArgument(const Line& l, const OpSpec& spec, int i, const Word& t, Instr* in);
    bool validateMessageBox(const Line& l, const Word& t, const Instr& in);
    void fileCommand(const Line& l, const Words& toks, bool dead = false);

    CodeBlock& m_block;
    FlowReader& m_flow;
    int m_count = 0; // of instructions, in the whole script
};

} // namespace updraft::uds
