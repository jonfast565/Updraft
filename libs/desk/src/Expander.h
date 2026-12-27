// +--------------------------------------------------------------------------------------------------+
// | File:        Expander.h                                                                          |
// | Description: Turns steps into entries, one after another.                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/MacroTimeline.h"

#include <set>

namespace updraft::desk
{

// Turns steps into entries, one after another.
class Expander
{
    using Kind = fleet::MacroStep::Kind;

public:
    explicit Expander(std::optional<MacroTimeline::Point> from)
        : m_at(from)
    {}

    void step(const fleet::Macro& m, const fleet::MacroStep& s, int index);

    std::vector<MacroTimeline::Entry> take() { return std::move(m_out); }

private:
    void add(int after, InputEvent e) { m_out.push_back({ m_now + after, m_step, std::move(e) }); }

    void glide(std::optional<MacroTimeline::Point> from, MacroTimeline::Point to, int start, int ms);

    void click(const fleet::MacroStep& s);

    void drag(const fleet::MacroStep& s);

    // A modifier an earlier press step holds stays down: the combination neither presses nor releases it.
    void combo(const fleet::KeyCombo& c);

    void type(const std::string& text);

    std::optional<MacroTimeline::Point> m_at;
    int m_now = 0;
    int m_step = 0;
    int m_display = 0;
    std::set<std::uint16_t> m_held;
    std::vector<MacroTimeline::Entry> m_out;
};

} // namespace updraft::desk
