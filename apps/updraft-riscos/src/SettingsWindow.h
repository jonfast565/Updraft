// +--------------------------------------------------------------------------------------------------+
// | File:        SettingsWindow.h                                                                    |
// | Description: This computer's settings: legacy::SettingsBook says what is in it.                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ListPane.h"
#include "TextPane.h"
#include "updraft/legacy/Cli.h"
#include "updraft/legacy/Host.h"
#include "updraft/legacy/SettingsBook.h"
#include "Window.h"

#include <string>
#include <vector>

namespace updraft::riscos
{

// This computer's settings: legacy::SettingsBook says what is in it. Files and folders come from the Filer: they are
// dropped on it.
class SettingsWindow : public Window
{
public:
    static void run(legacy::Cli& cli, legacy::Host& host, const std::string& folder); // until it is closed

protected:
    void clicked(int icon, int button, int x, int y) override;
    void typed(int icon) override;
    bool key(int code) override;

    void closed() override { leave(); }

    void dropped(const std::string& path) override;

private:
    using Book = legacy::SettingsBook;
    using Do = Book::Do;

    SettingsWindow(legacy::Cli& cli, legacy::Host& host, const std::string& folder);

    void show();
    void showField();
    void showButtons();
    std::vector<Book::Button> foot() const; // from the right; the last one stands on the left
    void showLines();
    void press(Do what);
    void open();
    void leave();
    void save(const char* verb, const std::string& text);
    void choices(int icon, const std::vector<std::string>& names, int chosen, void (Book::*pick)(int));

    legacy::Cli& m_cli;
    legacy::Host& m_host;
    std::string m_folder;
    Book m_book;
    ListPane m_list;
    TextPane m_said;
    int m_view;
    int m_viewMenu;
    int m_group;
    int m_label;
    int m_check;
    int m_choice;
    int m_choiceMenu;
    int m_typed;
    int m_secret;
    std::vector<int> m_do;
    std::vector<int> m_foot;
    bool m_done = false;
};

} // namespace updraft::riscos
