// +--------------------------------------------------------------------------------------------------+
// | File:        HelpWindow.h                                                                        |
// | Description: The help: its topics in a list, and beside it the chosen one.                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ListPane.h"
#include "NotesPane.h"
#include "updraft/legacy/HelpText.h"

#include <functional>
#include <vector>

#include <Events.h>

namespace updraft::macos9
{

// The help: its topics in a list, and beside it the chosen one. It has the keyboard and the mouse until it is closed.
class HelpWindow
{
public:
    using Others = std::function<void(EventRecord&)>; // what happens to the main window

    static void run(int topic, const Others& others);

private:
    explicit HelpWindow(int topic);
    ~HelpWindow();
    void loop(const Others& others);
    void handle(EventRecord& e, const Others& others);
    void mouse(EventRecord& e);
    void click(Point at, short modifiers);
    void key(const EventRecord& e);
    void choose(int topic);
    void redraw();
    void draw();

    std::vector<legacy::HelpText::Topic> m_topics;
    WindowPtr m_window;
    ControlHandle m_root = nullptr;
    ListPane m_list;
    NotesPane m_text;
    ControlHandle m_close;
    bool m_active = true;
    bool m_done = false;
};

} // namespace updraft::macos9
