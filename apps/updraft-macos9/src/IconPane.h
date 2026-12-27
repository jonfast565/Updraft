// +--------------------------------------------------------------------------------------------------+
// | File:        IconPane.h                                                                          |
// | Description: Icons in rows, as in a window of the Finder: under each its name, and below that    |
// |              how it stands.                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ScrollBar.h"

#include <functional>
#include <string>
#include <vector>

namespace updraft::macos9
{

// Icons in rows, as in a window of the Finder: under each its name, and below that how it stands. With nothing to say
// there, a long name has both lines.
class IconPane
{
public:
    struct Item
    {
        std::string name;
        std::string state;
    };

    using Picture = std::function<void(int index, Point at)>; // draws the icon of one

    IconPane(WindowPtr window, ControlHandle inside, Picture picture);
    void place(const Rect& frame);

    void show(bool visible) { m_bar.show(visible); }

    void fill(std::vector<Item> items, int chosen); // chosen -1: none
    void draw(bool active) const;

    bool holds(Point at) const { return PtInRect(at, &m_frame) && at.h < m_frame.right - ScrollBar::kWidth; }

    void click(Point at); // beside them all: none
    void move(int by);    // by one, by columns() to the next row
    void choose(int index);

    int columns() const { return (m_frame.right - ScrollBar::kWidth - m_frame.left - 2) / kWide; }

    int page() const { return rows() * columns(); }

    bool owns(ControlHandle control) const { return m_bar.is(control); }

    void scroll(Point at, short modifiers) { m_bar.click(at, modifiers); }

    int chosen() const { return m_chosen; }

private:
    static constexpr int kWide = 105;
    static constexpr int kHigh = 58;
    static constexpr int kIcon = 32;
    static constexpr int kLine = 11;

    int rows() const { return (m_frame.bottom - m_frame.top) / kHigh; }

    Rect inside() const;
    void drawItems() const;
    void drawItem(int index) const;
    void drawName(const std::string& name, int left, int baseline, bool chosen) const;

    ScrollBar m_bar;
    Picture m_picture;
    Rect m_frame = {};
    std::vector<Item> m_items;
    int m_chosen = -1;
};

} // namespace updraft::macos9
