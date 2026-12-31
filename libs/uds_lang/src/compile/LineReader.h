// +--------------------------------------------------------------------------------------------------+
// | File:        LineReader.h                                                                        |
// | Description: What everything that reads lines of a script shares: how a problem is reported and  |
// |              what a text may hold.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../Line.h"
#include "../ScriptText.h"
#include "../Word.h"
#include "ScriptUnit.h"

#include <cstddef>
#include <functional>
#include <string>
#include <vector>

namespace updraft::uds
{

// What everything that reads lines of a script shares: how a problem is reported and what a text may hold.
class LineReader
{
public:
    explicit LineReader(ScriptUnit& unit)
        : m_unit(unit),
          m_prog(unit.prog)
    {}

    LineReader(const LineReader&) = delete;
    LineReader& operator=(const LineReader&) = delete;

protected:
    using T = ScriptText;
    using Words = std::vector<Word>;

    ~LineReader() = default;

    void diag(const Line& l, int col, const std::string& msg);

    void err(const Line& l, const Word& t, const std::string& msg) { diag(l, t.col, msg); }

    void err(const Line& l, const std::string& msg) { diag(l, 1, msg); }

    bool otherOs(const std::string& suffixOs) const { return !suffixOs.empty() && suffixOs != m_unit.targetOs; }

    bool varKnown(const std::string& u) const;
    bool checkString(const Line& l, const Word& t, const std::string& s);

    using TakeFlag = std::function<bool(const Word& flag, const std::string& name, const Word& value)>;
    // Every flag here has a value; what is no flag goes to `pos`.
    bool flagsWithValues(const Line& l, const Words& t, std::size_t from, std::vector<std::string>* pos,
                         const TakeFlag& take);
    // A payload-relative path, cleaned; *ok is false for an absolute one (a drive letter is the second UTF-16 unit) or
    // one that climbs with "..".
    static std::string cleanRel(const std::string& s, bool* ok);

    ScriptUnit& m_unit;
    Program& m_prog;
};

} // namespace updraft::uds
