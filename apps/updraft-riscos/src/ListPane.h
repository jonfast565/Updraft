// +--------------------------------------------------------------------------------------------------+
// | File:        ListPane.h                                                                          |
// | Description: A list with columns: the headings stand in the window it is in, the rows scroll     |
// |              below them.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Window.h"

#include <functional>
#include <string>
#include <vector>

namespace updraft::riscos
{

// A list with columns: the headings stand in the window it is in, the rows scroll below them.
class ListPane : public Window
{
public:
    using Row = std::vector<std::string>;

    struct Column
    {
        std::string title;
        int percent = 0;
    };

    static constexpr int kRow = 40;
    static constexpr int kHeading = 44; // the height of the headings
    static constexpr int kMostColumns = 5;

    static constexpr int height(int rows) { return kHeading + rows * kRow; }

    static constexpr int rowsIn(int high) { return (high - kHeading) / kRow; } // whole ones

    ListPane(Window& in, int wide);

    void place(const Box& at); // with the headings
    void visible(bool on);
    void fill(const std::vector<Column>& columns, std::vector<Row> rows, int chosen);

    int chosen() const { return m_chosen; }

    void choose(int row);        // and shows it, without telling
    bool move(int code);         // a key that goes up or down
    int heading(int icon) const; // the column of this icon of the outer window, -1 = none

    std::function<void(int row)> onChoose;
    std::function<void(int row)> onOpen;                   // clicked twice
    std::function<void(int row, const Box& at)> onPicture; // draws it, 32 wide

protected:
    void draw(const Box& part) override;
    void clicked(int icon, int button, int x, int y) override;

private:
    void headings();

    int m_wide;
    Box m_at;
    bool m_visible = false;
    std::vector<int> m_heads; // icons of the outer window
    Window& m_in;
    std::vector<Column> m_columns;
    std::vector<Row> m_rows;
    int m_chosen = -1;
    int m_last = -1; // clicked, and when
    unsigned m_when = 0;
};

} // namespace updraft::riscos
