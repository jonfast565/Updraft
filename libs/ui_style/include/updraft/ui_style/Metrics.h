#pragma once
#include "updraft/ui_style/Export.h"

class QWidget;

namespace updraft::ui_style {

// The one spacing scale. A layout uses these names, never a number of its own.
class UPDRAFT_UI_STYLE_EXPORT Metrics {
public:
    static constexpr int Tight = 4;     // a label and its hint
    static constexpr int Small = 8;     // controls in a row
    static constexpr int Medium = 12;   // inside a card, rows of a form
    static constexpr int Large = 16;    // between cards, around a page
    static constexpr int Page = 20;     // around a dialog
    static constexpr int Sidebar = 184;
    static constexpr int Inspector = 420;   // least width of a detail pane
    static int rowHeight(const QWidget *w);   // of a table or list, from its font
};

} // namespace updraft::ui_style
