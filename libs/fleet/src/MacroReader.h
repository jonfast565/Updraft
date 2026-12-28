// +--------------------------------------------------------------------------------------------------+
// | File:        MacroReader.h                                                                       |
// | Description: Reads one macro.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Text.h"
#include "updraft/fleet/Macro.h"
#include "updraft/fleet/MacroStep.h"

#include <algorithm>
#include <cmath>
#include <set>

namespace updraft::fleet
{

// Reads one macro. Each function returns false with the reason in m_why.
class MacroReader
{
    using Kind = MacroStep::Kind;

public:
    explicit MacroReader(std::string* why)
        : m_why(why)
    {}

    bool read(const base::Json& o, Macro* out);

    bool step(const base::Json& o, MacroStep* s);

private:
    using Number = Macro::Number;
    using StepFn = bool (MacroReader::*)(const base::Json&, MacroStep*);

    struct Verb
    {
        const char* name;
        Kind kind;
        StepFn read;
        const char* extra;
    }; // extra: the one more field it may have

    static const std::vector<Verb>& verbs();

    bool fail(std::string why);

    static bool known(const base::Json& o, const std::set<std::string_view>& keys)
    {
        const auto matches = [&](const auto& e)
        {
            return !e.first.empty() && keys.contains(e.first);
        };

        return std::all_of(o.object().begin(), o.object().end(), matches);
    }

    static std::string at(std::size_t step) { return "step " + std::to_string(step + 1) + ": "; }

    static bool whole(const base::Json& o, const char* key, Number which, int def, int* out);

    bool name(const base::Json& v, std::string* out)
    {
        *out = v.asString();

        return (v.isString() && Macro::goodName(*out)) || fail("name must be one line of 1 to 80 characters");
    }

    static bool point(const base::Json& v, double* x, double* y);

    bool time(const base::Json& o, int* ms)
    {
        return whole(o, "ms", Number::Duration, 0, ms) || fail("ms must be 0 to 60000");
    }

    bool move(const base::Json& o, MacroStep* s)
    {
        return (point(o["move"], &s->x, &s->y) || fail("move must be [x, y] with both from 0 to 1")) && time(o, &s->ms);
    }

    bool drag(const base::Json& o, MacroStep* s);

    bool click(const base::Json& o, MacroStep* s);

    bool wait(const base::Json& o, MacroStep* s)
    {
        return whole(o, "wait", Number::Wait, 0, &s->ms) || fail("wait must be 0 to 600000 ms");
    }

    bool key(const base::Json& o, MacroStep* s);

    bool hold(const base::Json& o, MacroStep* s);

    bool text(const base::Json& o, MacroStep* s);

    bool scroll(const base::Json& o, MacroStep* s);

    static std::string shown(const std::string& s) { return base::Text::leftUtf16(s, 40); }

    std::string* m_why;
    std::string m_reason;
};

} // namespace updraft::fleet
