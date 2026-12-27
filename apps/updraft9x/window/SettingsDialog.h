// +--------------------------------------------------------------------------------------------------+
// | File:        SettingsDialog.h                                                                    |
// | Description: legacy::SettingsBook in Windows' own controls: a list, and below it the check box,  |
// |              the drop-down list or the line of the chosen setting.                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ClientProcess.h"
#include "updraft/legacy/SettingsBook.h"

#include <string>
#include <windows.h>

#include <commctrl.h>

namespace updraft::win9x
{

// legacy::SettingsBook in Windows' own controls: a list, and below it the check box, the drop-down list or the line of
// the chosen setting.
class SettingsDialog
{
public:
    static void open(HWND owner, HINSTANCE program, const std::string& folder);

private:
    using Book = legacy::SettingsBook;
    using Do = Book::Do;

    SettingsDialog(HINSTANCE program, const std::string& folder);
    static INT_PTR CALLBACK received(HWND window, UINT message, WPARAM w, LPARAM l);
    void setUp();
    void command(int id, int what);
    bool notified(const NMHDR& what);
    void press(Do what);
    void enter();      // the key, and the button that has it
    void openOrTick(); // the chosen line, as a double click does
    void leave();      // one list back, or out of the window
    void join();
    void start(const char* verb, const std::string& text);
    std::string give(const std::string& text) const; // to the client in a file of its folder; "" or why not
    void watch();                                    // its end

    void showAll(); // everything that the book says
    void showViews();
    void showLines();
    void showLine(std::size_t number, const Book::Line& line);
    void showField();
    void showButtons();
    void showSaid();
    void button(int id, const Book::Button* b) const;
    void text(int id, const std::string& text) const; // when it is another
    std::string typed(int id) const;
    bool askFirst(const std::string& title, const std::string& text, const std::string& button) const;

    HWND item(int id) const { return GetDlgItem(m_window, id); }

    LRESULT send(int id, UINT message, WPARAM w = 0, LPARAM l = 0) const
    {
        return SendMessageA(item(id), message, w, l);
    }

    bool put(int id, RECT at) const;

    void show(int id, bool visible) const { ShowWindow(item(id), visible ? SW_SHOWNA : SW_HIDE); }

    HWND m_window = nullptr;
    HINSTANCE m_program;
    std::string m_folder;
    ClientProcess m_client;
    Book m_book{ legacy::Charset::Name::Windows1252 };
    std::vector<Book::Line> m_lines; // that the list shows
    int m_columns = 0;               // that it shows
    std::vector<std::string> m_views;
    std::vector<std::string> m_choices;
    bool m_filling = false; // the controls change because the program fills them
};

} // namespace updraft::win9x
