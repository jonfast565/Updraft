// +--------------------------------------------------------------------------------------------------+
// | File:        MacroRecorder.h                                                                     |
// | Description: Turns the input of a control session into a macro short enough to read and edit: a  |
// |              move only where something happens, clicks counted, key combinations by name.        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Frame.h"
#include "updraft/desk/InputEvent.h"
#include "updraft/fleet/Macro.h"
#include "updraft/fleet/MacroStep.h"

#include <optional>
#include <string>
#include <vector>

namespace updraft::desk
{

// Turns the input of a control session into a macro short enough to read and edit: a move only where something
// happens, clicks counted, key combinations by name. Typed keys become key steps, as the viewer sends keys, not text.
class UPDRAFT_DESK_EXPORT MacroRecorder
{
public:
    explicit MacroRecorder(int display = 0)
        : m_display(display)
    {}

    void add(const InputEvent& e, Clock::time_point at);

    bool full() const { return m_steps.size() + 2 * m_held.size() + 4 >= fleet::Macro::kMaxSteps; }

    // What was recorded, with anything still held released. Null when nothing was.
    std::optional<fleet::Macro> finish(const std::string& name);

private:
    struct Held
    {
        std::uint16_t usage;
        std::size_t step;
        Clock::time_point at;
    };

    static double tidy(double v);

    void button(const InputEvent& e, Clock::time_point at);
    void keyDown(std::uint16_t usage, Clock::time_point at);
    void keyUp(std::uint16_t usage, Clock::time_point at);
    void addHeldModifiers(fleet::MacroStep* step) const;
    void takeOut(std::size_t step);
    void reach(Clock::time_point at); // the pause and the move before a step
    fleet::MacroStep& push(fleet::MacroStep::Kind kind);

    int m_display;
    std::vector<fleet::MacroStep> m_steps;
    std::vector<Held> m_held;
    std::optional<Clock::time_point> m_last; // when the last step ended
    double m_x = 0;
    double m_y = 0;
    double m_shownX = -1;
    double m_shownY = -1;
    bool m_moved = false;
    double m_downX = 0;
    double m_downY = 0;
    Clock::time_point m_downAt{};
};

} // namespace updraft::desk
