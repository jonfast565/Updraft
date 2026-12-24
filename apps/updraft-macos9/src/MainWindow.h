#pragma once
#include "ListPane.h"
#include "NotesPane.h"
#include "Question.h"
#include "updraft/lite/Cli.h"
#include "updraft/lite/Contents.h"

#include <string>

namespace updraft::macos9 {

// The one window: Mac OS 9's own controls, filled from lite::Contents.
class MainWindow {
public:
    using Action = lite::Contents::Action;

    MainWindow(lite::Cli &cli, Question::Clock now);

    void act(Action action);                        // asks first where it has to, and waits for its end
    void filter(lite::Contents::Filter filter);     // the history
    void copy() const;                              // the chosen entry of the history
    bool canCopy() const { return !copied().empty(); }
    const lite::Contents &contents() const { return m_contents; }
    bool can(Action action) const { return m_contents.can(action); }
    void step(const lite::Step &step) { m_contents.bars().step(step); }
    void progress(int percent);                     // of what it is doing
    void working(const std::string &what);          // the engine says what it is doing

    void update();
    void activate(bool active);
    void click(const EventRecord &event);           // follows the mouse until the button is let go
    void key(char c);
    WindowPtr window() const { return m_window; }

private:
    using Tab = lite::Contents::Tab;
    struct Button { Action action; ControlHandle control; };

    ControlHandle add(short kind, const Rect &place, const char *title, ControlHandle inside, bool small = false, short value = 0, short most = 1);
    void addTabs();
    void openTab(int tab);
    void selected(int row);
    void showList();
    void showDetail();
    void showState();
    void redraw();
    void redraw(const Rect &part);
    std::string copied() const { return m_tab == Tab::History ? m_contents.copied(m_list.chosen()) : std::string(); }
    void drawIcon() const;
    static void text(ControlHandle control, const std::string &s);
    static void enable(ControlHandle control, bool can) { can ? platinum::ActivateControl(control) : platinum::DeactivateControl(control); }

    lite::Cli &m_cli;
    Question::Clock m_now;
    lite::Contents m_contents;
    Tab m_tab = Tab::Updates;
    bool m_active = true;
    WindowPtr m_window;
    void showProgress();
    Boolean m_unknown = false;                       // how the progress bar is set
    ControlHandle m_root = nullptr, m_tabs, m_group, m_text, m_status, m_place, m_progress, m_all;
    Button m_buttons[3];
    ListPane m_list;
    NotesPane m_notes;
};

} // namespace updraft::macos9
