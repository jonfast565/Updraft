// +--------------------------------------------------------------------------------------------------+
// | File:        ListPane.h                                                                          |
// | Description: A list with columns as the Finder's: Mac OS 9 draws its frame, headings and scroll  |
// |              bar, and has no control for all of it.                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ScrollBar.h"
#include "updraft/legacy/Contents.h"

#include <functional>
#include <vector>

namespace updraft::macos9
{

// A list with columns as the Finder's: Mac OS 9 draws its frame, headings and scroll bar, and has no control for all of
// it.
class ListPane
{
public:
    ListPane(WindowPtr window, ControlHandle inside);

    void place(const Rect& frame);
    void fill(const std::vector<legacy::Contents::Column>& columns, std::vector<legacy::Contents::Row> rows, int chosen,
              bool choose); // choose false: only to read; chosen -1: nothing yet
    void change(std::vector<legacy::Contents::Row> rows,
                int chosen); // as many as before: it stays where it is, as far as the chosen one shows

    void pictures(std::function<void(int row, Point at, bool chosen)> draw)
    {
        m_picture = std::move(draw);
    } // a small one before each name

    void show(bool visible) { m_bar.show(visible); }

    int heading(Point at) const; // the column whose heading is there, -1 = none
    void draw(bool active) const;

    bool holds(Point at) const { return PtInRect(at, &m_frame) && at.h < m_frame.right - ScrollBar::kWidth; }

    void click(Point at);
    void move(int by);
    void choose(int row);

    int page() const { return visible() - 1; }

    bool owns(ControlHandle control) const { return m_bar.is(control); }

    void scroll(Point at, short modifiers) { m_bar.click(at, modifiers); }

    int chosen() const { return m_chosen; }

private:
    static constexpr int kRow = 18;

    int visible() const { return (m_frame.bottom - m_frame.top) / kRow - 1; }

    void drawHeadings(bool active) const;
    void drawRow(int index) const;
    void drawRows() const;

    ScrollBar m_bar;
    Rect m_frame = {};
    std::vector<legacy::Contents::Column> m_columns;
    std::vector<legacy::Contents::Row> m_rows;
    std::function<void(int row, Point at, bool chosen)> m_picture;
    int m_chosen = -1;
    bool m_choose = false;
};

} // namespace updraft::macos9
