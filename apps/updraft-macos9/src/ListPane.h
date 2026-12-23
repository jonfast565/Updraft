#pragma once
#include "ScrollBar.h"
#include "updraft/lite/Contents.h"

#include <vector>

namespace updraft::macos9 {

// A list with columns as the Finder's: Mac OS 9 draws its frame, headings and scroll bar, and has no control for all of it.
class ListPane {
public:
    ListPane(WindowPtr window, ControlHandle inside);

    void place(const Rect &frame);
    void fill(const std::vector<lite::Contents::Column> &columns, std::vector<lite::Contents::Row> rows, int chosen);   // chosen -1: only to read
    void draw(bool active) const;
    bool holds(Point at) const { return PtInRect(at, &m_frame) && at.h < m_frame.right - ScrollBar::kWidth; }
    void click(Point at);
    void move(int by);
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
    static void drawText(const std::string &text, int left, int top, int width);

    ScrollBar m_bar;
    Rect m_frame = {};
    std::vector<lite::Contents::Column> m_columns;
    std::vector<lite::Contents::Row> m_rows;
    int m_chosen = -1;
};

} // namespace updraft::macos9
