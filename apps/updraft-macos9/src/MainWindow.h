#pragma once
#include "ListPane.h"
#include "NotesPane.h"
#include "updraft/lite/Cli.h"
#include "updraft/lite/Contents.h"

#include <string>

namespace updraft::macos9 {

// The one window: Mac OS 9's own controls, filled from lite::Contents.
class MainWindow {
public:
    using Action = lite::Contents::Action;

    explicit MainWindow(lite::Cli &cli);

    void act(Action action);                        // and waits for it
    bool can(Action action) const { return m_contents.can(action); }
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
    void drawIcon() const;
    static void text(ControlHandle control, const std::string &s);
    static void enable(ControlHandle control, bool can) { can ? platinum::ActivateControl(control) : platinum::DeactivateControl(control); }

    lite::Cli &m_cli;
    lite::Contents m_contents;
    Tab m_tab = Tab::Software;
    bool m_active = true;
    WindowPtr m_window;
    ControlHandle m_root = nullptr, m_tabs, m_group, m_text, m_status, m_place, m_progress;
    Button m_buttons[3];
    ListPane m_list;
    NotesPane m_notes;
};

} // namespace updraft::macos9
