// +--------------------------------------------------------------------------------------------------+
// | File:        List.h                                                                              |
// | Description: The class List                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Pictures.h"
#include "Row.h"
#include "commctrl.h"

#include <windows.h>
#include <cstdlib>
#include <cstring>
#include <cstddef>
#include <cstdint>

namespace updraft::win16
{

class List
{
public:
    static List* of(HWND window);
    static List* ofHead(HWND head, int* column);
    static List* open(HWND window, LONG style);

    LRESULT asked(UINT message, WPARAM w, LPARAM l);
    void opened();
    void closed();
    void chosen();
    void key(int code);
    void clicked(int column);
    void draw(const std::uint8_t* item) const;
    void notify(int code, int row, UINT before, UINT after) const;
    void arrange();
    void show(bool is);
    void remake(LONG style);
    void fill();
    void redraw(bool is);

    HWND window;
    HWND parent;
    int id;
    LONG style; // as the program knows it
    RECT whole; // with the labels, in the parent
    bool visible;
    bool remaking;
    // of an entry with its picture
    int wide;
    int high;
    int columns;
    int width[Row::kColumns];
    HWND head[Row::kColumns];
    Row* rows;
    int count;
    int room;
    int row; // the chosen one
    bool drawn;
    Pictures* pictures;

private:
    static int headHigh();

    bool icons() const { return (style & LVS_TYPEMASK) == LVS_ICON; }

    int insert(const LVITEMA& cell);
    void set(int row, int column, const char* text);
    void removeRow(int row);
    void choose(int row);
    void line(int row, char* to, std::size_t size) const;
    void replace(int row);
    void stops() const;
    bool insertColumn(int at, const LVCOLUMNA& c);
    bool removeColumn(int at);
};

} // namespace updraft::win16

using namespace updraft::win16;
