// +--------------------------------------------------------------------------------------------------+
// | File:        Menu.h                                                                              |
// | Description: A menu of the desktop, made anew each time it opens.                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace updraft::riscos
{

// A menu of the desktop, made anew each time it opens. The Wimp reads it from here while it is open.
class Menu
{
public:
    struct Item
    {
        std::string text;
        std::function<void()> act = {};
        bool can = true;
        bool ticked = false;
        bool line = false; // below it
        std::shared_ptr<Menu> more = {};
    };

    Menu(std::string title, std::vector<Item> items);

    int* block() { return m_block.data(); }

    int high() const; // in OS units
    void choose(const int* path) const;

    bool empty() const { return m_items.empty(); }

private:
    std::string m_title;
    std::vector<Item> m_items;
    std::vector<int> m_block;
};

} // namespace updraft::riscos
