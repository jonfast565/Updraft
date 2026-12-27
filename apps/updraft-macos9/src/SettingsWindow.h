// +--------------------------------------------------------------------------------------------------+
// | File:        SettingsWindow.h                                                                    |
// | Description: legacy::SettingsBook in the Mac's own controls: a list, and below it the check box, |
// |              the pop-up menu or the line of the chosen setting.                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "LinePane.h"
#include "ListPane.h"
#include "updraft/legacy/Cli.h"
#include "updraft/legacy/Host.h"
#include "updraft/legacy/SettingsBook.h"

#include <functional>
#include <string>
#include <vector>

#include <Events.h>

namespace updraft::macos9
{

// legacy::SettingsBook in the Mac's own controls: a list, and below it the check box, the pop-up menu or the line of
// the chosen setting. It has the keyboard and the mouse until it is closed.
class SettingsWindow
{
public:
    static constexpr short kChoices = 137;            // the menu that opens at a field: main.cpp makes it
    using Others = std::function<void(EventRecord&)>; // what happens to the main window

    static void run(legacy::Cli& cli, legacy::Host& host, const std::string& folder, const Others& others);

private:
    using Book = legacy::SettingsBook;
    using Do = Book::Do;

    struct Button
    {
        Do what;
        ControlHandle control;
        bool there = false;
        bool can = false;
    };

    static std::string dots(const std::string& s);

    SettingsWindow(legacy::Cli& cli, legacy::Host& host, const std::string& folder);
    ~SettingsWindow();
    void loop(const Others& others);
    void handle(EventRecord& e, const Others& others);
    void mouse(EventRecord& e);
    void click(Point at, short modifiers);
    void key(const EventRecord& e);
    void keyInList(char c);

    void press(Do what);
    void enter();
    void leave();
    void openOrTick();
    void choose(int row);
    int popUp(const Rect& at, const std::vector<std::string>& names, int chosen) const; // -1: none
    void typed();
    void folderOfProgram();
    void join();
    void save(const char* verb, const std::string& text);
    static bool pickFile(OSType type, std::string* path); // "" type: any
    bool confirm(const std::string& title, const std::string& text, const std::string& button) const;

    void show(); // everything that the book says
    void showButtons();
    void redraw(const Rect& part);
    void draw();
    void drawPopUp(const Rect& at, const std::string& text, bool can) const;

    legacy::Cli& m_cli;
    legacy::Host& m_host;
    std::string m_folder;
    Book m_book{ legacy::Charset::Name::MacRoman };
    Book::Field m_field;
    WindowPtr m_window;
    ControlHandle m_root = nullptr;
    ControlHandle m_where;
    ControlHandle m_label;
    ControlHandle m_check;
    ControlHandle m_said;
    Button m_buttons[Book::kMostButtons];
    Button m_foot[4];
    ListPane m_list;
    LinePane m_line;
    int m_rows = -1; // that the list has, and of which list
    std::string m_title;
    unsigned long m_clicked = 0; // when, in ticks, and on which line
    int m_clickedRow = -1;
    bool m_active = true;
    bool m_done = false;
};

} // namespace updraft::macos9
