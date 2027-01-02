// +--------------------------------------------------------------------------------------------------+
// | File:        Desktop.h                                                                           |
// | Description: Updraft as a task of the desktop: what the Wimp tells it goes to the windows from   |
// |              here.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Menu.h"

#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <string>

namespace updraft::riscos
{

class Window;

// Updraft as a task of the desktop: what the Wimp tells it goes to the windows from here. The engine works between two
// events, and gives the others their turn with rest().
class Desktop
{
public:
    static constexpr const char* kName = "Updraft";

    static std::string start();                       // "" or why there is no desktop
    static std::string startUnseen(const char* name); // the same, without an icon on the icon bar
    static void stop();

    static int task() { return s_task; }

    static void poll(int hundredths); // waits so long at most for something to do, and does it
    static void rest();               // the others' turn, now and then: a short one

    static bool ends() { return s_ends; }

    static void end() { s_ends = true; }

    static void add(int handle, Window* window) { s_windows[handle] = window; }

    static void drop(int handle);

    // Only this window takes clicks and keys while it is open; null = all do. The one before.
    static Window* only(Window* window);

    static void menu(std::shared_ptr<Menu> menu, int x, int y);
    static void menuAtPointer(std::shared_ptr<Menu> menu);

    static int width(const std::string& text);                 // in the desktop's font
    static std::string cut(const std::string& text, int wide); // what fits, with an ellipsis
    static void say(const std::string& text);                  // in a box of the system
    static void copy(const std::string& text);                 // to the clipboard

    // While it holds, what a person does is kept, and done when it no longer does.
    static void hold(bool holds);

    static bool isKeeping() { return !s_kept.empty(); }

    static bool isBusy() { return s_busy > 0; }

    static void busy(bool busy); // the hourglass

    static inline std::function<void(int button)> onIcon;                // on the icon bar
    static inline std::function<void(const void*, std::size_t)> onEvent; // everything that happens
    static inline std::function<void()> onAgain;                         // somebody started it once more

private:
    static void take(int reason, int* block);
    static void click(const int* block);
    static void key(const int* block);
    static void chosen(const int* block);
    static void message(int* block);
    static void giveCopy(int* block);
    static void writeCopy(int* block);
    static Window* find(int handle);
    static int size(const int* block); // of a message

    static bool isPersons(int reason, const int* block);

    struct Kept
    {
        int reason;
        std::array<int, 64> block;
    };

    static inline bool s_holds = false;
    static inline std::deque<Kept> s_kept;
    static inline int s_task = 0;
    static inline int s_busy = 0;
    static inline bool s_ends = false;
    static inline bool s_owns = false; // the clipboard
    static inline std::string s_copied;
    static inline std::uint32_t s_rested = 0;
    static inline std::map<int, Window*> s_windows;
    static inline Window* s_only = nullptr;
    static inline std::shared_ptr<Menu> s_menu;
    static inline int s_menuX = 0;
    static inline int s_menuY = 0;
};

} // namespace updraft::riscos
