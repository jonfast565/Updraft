// +--------------------------------------------------------------------------------------------------+
// | File:        MainWindow.h                                                                        |
// | Description: The one window: Mac OS 9's own controls, filled from legacy::Contents.              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ListPane.h"
#include "MacPrograms.h"
#include "NotesPane.h"
#include "Question.h"
#include "ShelfPane.h"
#include "updraft/legacy/Cli.h"
#include "updraft/legacy/Contents.h"
#include "updraft/legacy/Watch.h"

#include <string>
#include <vector>

namespace updraft::macos9
{

// The one window: Mac OS 9's own controls, filled from legacy::Contents.
class MainWindow
{
public:
    static constexpr short kSubjects = 136; // the menu of subjects for a request for help
    using Action = legacy::Contents::Action;

    MainWindow(legacy::Cli& cli, legacy::Host& host, const std::string& folder);

    void act(Action action);                      // asks first where it has to, and waits for its end
    void filter(legacy::Contents::Filter filter); // the history
    void find();       // in the open tab; This Computer has nothing to find, so it looks for software
    void copy() const; // the chosen entry of the history

    bool canCopy() const { return !copied().empty(); }

    const legacy::Contents& contents() const { return m_contents; }

    bool can(Action action) const
    {
        return m_contents.can(action) && (action != Action::End || m_tab == Tab::Programs) &&
               (action != Action::Stop || m_tab == Tab::Files);
    }

    void askForHelp(int subject);
    void settings(); // their window, until it is closed
    void help();     // the same, about the open page
    void idle();     // looks again at the programs while their tab is open
    void watch();    // checks when it is time, or when the fleet server has something for this computer

    bool isAsking() const { return m_asking; } // whether it has: nothing else may begin meanwhile

    void step(const legacy::Step& step) { m_contents.bars().step(step); }

    void progress(int percent);            // of what it is doing
    void working(const std::string& what); // the engine says what it is doing

    void update();
    void activate(bool active);
    void click(const EventRecord& event); // follows the mouse until the button is let go
    void key(char c);

    WindowPtr window() const { return m_window; }

    ShelfPane& shelf(); // brings it to the front

    bool isRenewed() const { return m_renewed; } // it replaced itself: the new one takes over

private:
    using Tab = legacy::Contents::Tab;

    struct Button
    {
        Action action;
        ControlHandle control;
    };

    void addTabs();
    void openTab(int tab);
    void behind(const EventRecord& e);
    void selected(int row);

    bool isBrief() const
    {
        return m_tab == Tab::Computer || isLive() || (m_tab == Tab::Updates && !m_contents.hasNotes());
    } // a text and a button below the list, no notes

    void arrange();
    void look();
    void endProgram();
    void stopFiles();

    bool isLive() const { return m_tab == Tab::Programs || m_tab == Tab::Files; } // what it shows changes by itself

    void subjects(); // the menu of them, at the button
    void showList();
    void showDetail();
    void showState();
    void showProgress();
    void redraw();
    void redraw(const Rect& part);

    std::string copied() const { return m_tab == Tab::History ? m_contents.copied(m_list.chosen()) : std::string(); }

    void drawIcon() const;

    legacy::Cli& m_cli;
    legacy::Host& m_host;
    std::string m_folder;
    Question::Clock m_now;
    legacy::Contents m_contents;
    Tab m_tab = Tab::Updates;
    bool m_active = true;
    WindowPtr m_window;
    Boolean m_unknown = false; // how the progress bar is set
    ControlHandle m_root = nullptr;
    ControlHandle m_tabs;
    ControlHandle m_what;
    ControlHandle m_find;
    ControlHandle m_group;
    ControlHandle m_text;
    ControlHandle m_about;
    ControlHandle m_said;
    ControlHandle m_act;
    ControlHandle m_status;
    ControlHandle m_place;
    ControlHandle m_progress;
    ControlHandle m_all;
    Button m_buttons[3];
    ListPane m_list;
    MacPrograms m_programs;
    std::vector<legacy::Contents::Row> m_running; // the programs that the list shows
    bool m_renewed = false;
    bool m_asking = false;
    unsigned long m_nextLook = 0; // in ticks
    NotesPane m_notes;
    ShelfPane m_shelf;
    legacy::Watch m_watch;
};

} // namespace updraft::macos9
