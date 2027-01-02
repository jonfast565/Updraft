// +--------------------------------------------------------------------------------------------------+
// | File:        MainWindow.h                                                                        |
// | Description: The one window, filled from legacy::Contents: the pages in the same order as in     |
// |              every other client.                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "HelpWindow.h"
#include "IconPane.h"
#include "ListPane.h"
#include "Menu.h"
#include "Pictures.h"
#include "RiscHost.h"
#include "Tasks.h"
#include "TextPane.h"
#include "updraft/legacy/Cli.h"
#include "updraft/legacy/Contents.h"
#include "updraft/legacy/Watch.h"
#include "Window.h"

#include <memory>
#include <string>
#include <vector>

namespace updraft::riscos
{

// The one window, filled from legacy::Contents: the pages in the same order as in every other client.
class MainWindow : public Window
{
public:
    using Action = legacy::Contents::Action;

    MainWindow(legacy::Cli& cli, RiscHost& host);

    using Window::show;
    void show();              // in front, with what is there now
    void act(Action action);  // asks first where it has to, and waits for its end
    void check(bool quietly); // what it does by itself
    void settings();
    void help();
    void idle(); // now and then

    void working(const std::string& what);

    void step(const legacy::Step& step) { m_contents.bars().step(step); }

    void progress(int percent);

    std::shared_ptr<Menu> iconMenu(); // of the icon on the icon bar

    bool isRenewed() const { return m_renewed; } // it replaced itself: the new one takes over

protected:
    void clicked(int icon, int button, int x, int y) override;
    void typed(int icon) override;
    bool key(int code) override;

private:
    using Tab = legacy::Contents::Tab;
    using Items = std::vector<Menu::Item>;

    void addIcons();
    void openTab(int tab);
    void arrange();
    void arrangeList(const Box& at);
    void showAll();
    void showList();
    void showShelf();
    void showDetail();
    legacy::Contents::Detail detail() const;
    void showState();
    void showProgress();
    void look();
    void endProgram();
    void stopFiles();
    void lookAgain();
    bool wantsCheck();

    bool isLive() const { return m_tab == Tab::Programs || m_tab == Tab::Files; } // what it shows changes by itself

    void shelfAsIcons(bool icons);
    void perform(const legacy::Contents::Task& task);
    void ended();
    void press(int icon);
    void copy();
    void selected(int row);
    void filterMenu(int which);

    bool hasText() const;

    bool hasNotes() const { return m_tab == Tab::Updates && m_contents.hasNotes(); }

    bool asIcons() const { return m_tab == Tab::Software && m_contents.shelf().icons(); }

    Menu::Item item(const char* text, Action action, bool line = false);
    std::shared_ptr<Menu> menu();
    std::shared_ptr<Menu> productMenu();
    std::shared_ptr<Menu> softwareMenu();
    std::shared_ptr<Menu> historyMenu();
    std::shared_ptr<Menu> subjectMenu();

    legacy::Cli& m_cli;
    RiscHost& m_host;
    std::string m_folder;
    legacy::Contents m_contents;
    Tasks m_tasks;
    Pictures m_pictures;
    Tab m_tab = Tab::Updates;
    ListPane m_list;
    IconPane m_icons;
    TextPane m_text;
    TextPane m_notes;
    HelpWindow m_help;
    legacy::Watch m_watch;

    std::vector<int> m_tabs;
    int m_findLabel = -1;
    int m_find = -1;
    std::vector<int> m_filters; // three choices, each with its button behind it
    int m_view = -1;
    int m_group = -1;
    int m_title = -1;
    int m_tones[3] = { -1, -1, -1 };
    int m_first = -1;
    int m_second = -1;
    int m_status = -1;
    int m_place = -1;
    int m_check = -1;
    int m_update = -1;
    int m_wells[2] = { -1, -1 };
    int m_bars[2] = { -1, -1 };

    std::uint32_t m_nextLook = 0;
    bool m_asking = false;
    bool m_renewed = false;
    int m_event = 0; // the chosen line of the history
    int m_fact = -1; // and of This Computer
    bool m_quiet = false;
};

} // namespace updraft::riscos
