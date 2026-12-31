// +--------------------------------------------------------------------------------------------------+
// | File:        Macro.h                                                                             |
// | Description: Mouse and keyboard input played back with exact timing.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet/Export.h"
#include "updraft/fleet/MacroStep.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::fleet
{

// Mouse and keyboard input played back with exact timing. It travels whole inside a signed command, so what runs is
// what was signed. The parser reads everything first and refuses the macro if any part is wrong.
struct UPDRAFT_FLEET_EXPORT Macro
{
    static constexpr std::size_t kMaxSteps = 2000;
    static constexpr std::size_t kMaxText = 2000; // characters in one text step
    static constexpr int kMaxRepeat = 1000;
    static constexpr std::int64_t kMaxMs = 10 * 60 * 1000; // the whole macro, repeats included
    // How long the steps without a time of their own take.
    static constexpr int kHoldMs = 30;
    static constexpr int kGapMs = 80;
    static constexpr int kKeyMs = 40;
    static constexpr int kCharMs = 30; // no less: see desk::TypingPace
    static constexpr int kTapMs = 10;
    static constexpr int kDragHoldMs = 30;

    // The rules read() goes by, one by one, for a form that checks each field as it is edited.
    enum class Number
    {
        Display,
        Repeat,
        Position,
        Duration,
        Wait,
        Clicks,
        Lines
    }; // Duration: of a move or a drag

    struct UPDRAFT_FLEET_EXPORT Range
    {
        double low = 0;
        double high = 0;
        bool whole = true;
        bool holds(double v) const; // not for NaN either
    };

    struct Fault
    {
        std::size_t step = 0;
        std::string why;
    }; // step: from 0

    static Range range(Number n);
    static bool goodName(std::string_view name);
    static bool goodText(std::string_view text);        // of a text step
    static std::string stepProblem(const MacroStep& s); // "" when read() takes it
    static std::optional<Fault>
    heldWrongly(const std::vector<MacroStep>& steps); // a key pressed twice, released unpressed, or never released

    std::string name;
    int display = 0;
    int repeat = 1;
    std::vector<MacroStep> steps;

    std::int64_t durationMs() const; // repeats included
    int characters() const;          // typed by one pass (what the history says instead of the text)

    static bool read(const base::Json& o, Macro* out, std::string* why);
    static std::optional<Macro> parse(std::string_view json, std::string* why); // a macro file
    static base::Json toJson(const Macro& m);
    static std::string pretty(const Macro& m); // for editing: one step a line

    static base::Json pointJson(double x, double y);
    static base::Json stepJson(const MacroStep& s);
};

} // namespace updraft::fleet
