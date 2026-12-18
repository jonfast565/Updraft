#pragma once
#include "updraft/ui_style/Export.h"

class QLayout;

namespace updraft::ui_style {

class UPDRAFT_UI_STYLE_EXPORT Layouts {
public:
    // Removes and destroys every item of the layout and the widgets they hold (takeAt hands ownership to the caller).
    static void clear(QLayout *layout);
};

} // namespace updraft::ui_style
