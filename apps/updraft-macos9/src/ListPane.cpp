#include "ListPane.h"

#include "MacFile.h"
#include "MacSystem.h"

#include <algorithm>

#include <Quickdraw.h>
#include <TextUtils.h>

namespace updraft::macos9 {

using namespace platinum;

namespace {
constexpr RGBColor kBlack = {0, 0, 0}, kWhite = {0xffff, 0xffff, 0xffff};
void use(RGBColor color) { MacSystem::color() ? RGBForeColor(&color) : ForeColor(color.red ? whiteColor : blackColor); }
} // namespace

ListPane::ListPane(WindowPtr window, ControlHandle inside) : m_bar(window, inside, [this] { drawRows(); }) {}

void ListPane::place(const Rect &frame)
{
    m_frame = frame;
    m_bar.place(frame);
}

void ListPane::fill(const std::vector<lite::Contents::Column> &columns, std::vector<lite::Contents::Row> rows, int chosen)
{
    m_columns = columns;
    m_rows = std::move(rows);
    m_chosen = chosen;
    m_bar.range(int(m_rows.size()), visible());
    if (chosen >= visible()) m_bar.scrollTo(chosen - visible() + 1);
}

void ListPane::draw(bool active) const
{
    const Rect inside = {short(m_frame.top + 1), short(m_frame.left + 1), short(m_frame.bottom - 1), short(m_frame.right - ScrollBar::kWidth)};
    DrawThemeListBoxFrame(&inside, active ? kActive : kInactive);
    drawHeadings(active);
    drawRows();
}

void ListPane::drawText(const std::string &text, int left, int top, int width)
{
    Str255 s;
    MacFile::pstring(text, s);
    UseThemeFont(kViewsFont, kSystemScript);
    TextMode(srcOr);
    use(kBlack);
    TruncString(short(width), s, TruncCode(0));   // at the end, with an ellipsis
    MoveTo(short(left), short(top + kRow - 5));
    DrawString(s);
}

void ListPane::drawHeadings(bool active) const
{
    const ButtonLook look = {active ? kActive : kInactive, 0, 0};
    const int width = m_frame.right - ScrollBar::kWidth - m_frame.left - 1;
    int left = m_frame.left + 1, share = 0;
    for (const lite::Contents::Column &c : m_columns) {
        share += c.percent;
        const int right = m_frame.left + 1 + width * share / 100;
        const Rect heading = {short(m_frame.top + 1), short(left), short(m_frame.top + kRow), short(right)};
        DrawThemeButton(&heading, kBevelButton, &look, nullptr, nullptr, nullptr, 0);
        drawText(c.title, left + 6, m_frame.top, right - left - 10);
        left = right;
    }
}

void ListPane::drawRow(int index) const
{
    const int top = m_frame.top + kRow * (index - m_bar.value() + 1), width = m_frame.right - ScrollBar::kWidth - m_frame.left - 1;
    const Rect line = {short(top), short(m_frame.left + 1), short(top + kRow), short(m_frame.right - ScrollBar::kWidth)};
    const bool colors = MacSystem::color();
    use(colors && index == m_chosen ? LMGetHiliteRGB() : kWhite);
    PaintRect(&line);
    if (index >= int(m_rows.size())) return;
    int share = 0;
    for (std::size_t i = 0; i < m_columns.size(); ++i) {
        const int left = m_frame.left + 1 + width * share / 100;
        drawText(m_rows[std::size_t(index)][i], left + 6, top, width * m_columns[i].percent / 100 - 10);
        share += m_columns[i].percent;
    }
    if (!colors && index == m_chosen) InvertRect(&line);
}

void ListPane::drawRows() const
{
    const Rect rest = {short(m_frame.top + kRow), short(m_frame.left + 1), short(m_frame.bottom - 1), short(m_frame.right - ScrollBar::kWidth)};
    RgnHandle before = NewRgn();
    GetClip(before);
    Rect clip = rest;
    ClipRect(&clip);
    for (int i = m_bar.value(); i <= m_bar.value() + visible(); ++i) drawRow(i);
    SetClip(before);
    DisposeRgn(before);
    use(kBlack);
}

void ListPane::click(Point at)
{
    const int row = (at.v - m_frame.top) / kRow - 1 + m_bar.value();
    if (m_chosen < 0 || at.v < m_frame.top + kRow || row >= int(m_rows.size())) return;
    m_chosen = row;
    drawRows();
}

// The chosen row, or what is shown when there is nothing to choose.
void ListPane::move(int by)
{
    const int top = m_bar.value();
    if (m_chosen >= 0) m_chosen = std::clamp(m_chosen + by, 0, std::max(0, int(m_rows.size()) - 1));
    m_bar.scrollTo(m_chosen < 0 ? top + by : std::clamp(top, m_chosen - visible() + 1, m_chosen));
    drawRows();
}

} // namespace updraft::macos9
