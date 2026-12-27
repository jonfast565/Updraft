// +--------------------------------------------------------------------------------------------------+
// | File:        ShelfPane.h                                                                         |
// | Description: The tab "Get Software": icons or a list, what narrows them down above it, and the   |
// |              chosen package below.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "IconPainter.h"
#include "IconPane.h"
#include "ListPane.h"
#include "updraft/legacy/Contents.h"
#include "updraft/legacy/Host.h"

#include <functional>
#include <optional>
#include <string>

namespace updraft::macos9
{

// The tab "Get Software": icons or a list, what narrows them down above it, and the chosen package below.
class ShelfPane
{
public:
    using Action = legacy::Contents::Action;
    using Redraw = std::function<void(const Rect&)>;

    ShelfPane(WindowPtr window, ControlHandle tabs, legacy::Contents& contents, legacy::Host& host,
              const std::string& folder, Redraw redraw);
    void show(bool visible);
    void read();       // the contents are new
    void showChosen(); // what is said about it and which buttons rest
    void draw(bool active) const;
    std::optional<Action> click(Point at, ControlHandle control, short modifiers); // what is to be done now
    std::optional<Action> key(char c);

    void icons(bool icons); // remembered on this Mac
    void filter(legacy::Shelf::By by, int index);
    void showAll();
    void find(); // asks what for
    static std::string what(const legacy::Contents& contents,
                            legacy::Contents::Tab tab); // "Design, Installed: \"letters\""

private:
    bool asIcons() const { return m_contents.shelf().icons(); }

    void fill();
    void again(); // fills and draws
    void chosen(int row);
    void choose(int row);
    void type(char c);

    legacy::Contents& m_contents;
    legacy::Host& m_host;
    std::string m_settings; // the file with the view
    Redraw m_redraw;
    IconPainter m_painter;
    ControlHandle m_what;
    ControlHandle m_find;
    ControlHandle m_view;
    ControlHandle m_group;
    ControlHandle m_text;
    ControlHandle m_first;
    ControlHandle m_remove;
    IconPane m_icons;
    ListPane m_list;
    bool m_shown = false;
    std::string m_typed;         // the start of a name...
    unsigned long m_typedAt = 0; // ...and when its last letter came
};

} // namespace updraft::macos9
