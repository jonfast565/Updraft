// +--------------------------------------------------------------------------------------------------+
// | File:        OpenedAgain.h                                                                       |
// | Description: Tells an app without a Dock icon that somebody opened it again. macOS starts no     |
// |              second program then, it only tells the running one, whose window may be closed.     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ui_style/Export.h"

#include <QObject>

#include <functional>

namespace updraft::ui_style
{

// Tells an app without a Dock icon that somebody opened it again. macOS starts no second program then, it only tells
// the running one, whose window may be closed. Elsewhere a second program starts, and nothing happens here.
class UPDRAFT_UI_STYLE_EXPORT OpenedAgain
{
public:
    static void tell(QObject* context, std::function<void()> show); // for as long as `context` lives; one at a time
};

} // namespace updraft::ui_style
