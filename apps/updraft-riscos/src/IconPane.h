// +--------------------------------------------------------------------------------------------------+
// | File:        IconPane.h                                                                          |
// | Description: Pictures with their names, in rows, like a directory in the Filer.                  |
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

// Pictures with their names, in rows, like a directory in the Filer.
class IconPane : public Window
{
public:
    struct Item
    {
        std::string name;
        std::string below;
    };

    IconPane(Window& in, int wide);

    void place(const Box& at);
    void fill(std::vector<Item> items, int chosen);
    void choose(int index);
    bool move(int code);

    std::function<void(int)> onChoose;
    std::function<void(int, const Box&)> onPicture; // 64 wide

protected:
    void draw(const Box& part) override;
    void clicked(int icon, int button, int x, int y) override;

private:
    static constexpr int kWide = 236;
    static constexpr int kHigh = 156;

    Box cell(int index) const { return { index % m_across * kWide, index / m_across * kHigh, kWide, kHigh }; }

    Window& m_in;
    int m_across;
    std::vector<Item> m_items;
    int m_chosen = -1;
};

} // namespace updraft::riscos
