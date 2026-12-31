// +--------------------------------------------------------------------------------------------------+
// | File:        FlowReader.h                                                                        |
// | Description: ${If}, ${While} and ${ForEach}: turns blocks into jumps, and says which lines of a  |
// |              script count for this system.                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "CodeBlock.h"
#include "ConditionReader.h"
#include "LineReader.h"

#include <optional>
#include <string>
#include <vector>

namespace updraft::uds
{

// ${If}, ${While} and ${ForEach}: turns blocks into jumps, and says which lines of a script count for this system.
class FlowReader : public LineReader
{
public:
    FlowReader(ScriptUnit& unit, CodeBlock& block)
        : LineReader(unit),
          m_block(block),
          m_conditions(unit)
    {}

    void read(const Line& l, const Words& toks, bool inBlock); // a line that begins with "${"

    // False in a branch that is never taken here: its lines are checked, and dropped.
    bool live() const { return m_frames.empty() ? true : m_frames.back().live; }

    void close(const Line& at); // the section or function ends

private:
    static constexpr int kMaxNesting = 64;

    struct Frame
    {
        enum Kind
        {
            If,
            While,
            ForEach
        } kind = If;

        bool parentLive = true;
        bool live = true;
        bool chainTaken = false;
        bool seenElse = false;
        int jf = -1;
        std::vector<int> endJumps;
        int loopTop = -1;
        std::string var;
        int line = 0;
    };

    // sets frame.live and emits the conditional jump
    void decide(Frame& f, const std::optional<Cond>& cond, const Line& l);
    bool nestingOk(const Line& l);
    void beginIf(const Line& l, const Words& toks);
    void elseIf(const Line& l, const Words& toks);
    void elseBranch(const Line& l);
    // at the end of an If branch: jump over the remaining branches and point the failed test here
    void closeBranch(Frame& f);
    void endBlock(const Line& l, Frame::Kind kind);
    void beginWhile(const Line& l, const Words& toks);
    void beginForEach(const Line& l, const Words& toks);

    CodeBlock& m_block;
    ConditionReader m_conditions;
    std::vector<Frame> m_frames;
};

} // namespace updraft::uds
