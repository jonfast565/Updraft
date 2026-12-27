// +--------------------------------------------------------------------------------------------------+
// | File:        WindowPlace.h                                                                       |
// | Description: Where a window was and how large, kept between two times it is open.                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/quick_style/Export.h"

#include <QString>

class QSettings;
class QWindow;

namespace updraft::quick_style
{

// Where a window was and how large, kept between two times it is open. One that was maximized is maximized again.
class UPDRAFT_QUICK_STYLE_EXPORT WindowPlace
{
public:
    static void save(QSettings& to, const QString& key, const QWindow& window);
    static void restore(const QSettings& from, const QString& key, QWindow& window); // before it is shown
    static void keep(QSettings* settings, const QString& key,
                     QWindow& window);  // both: now, and whenever it is closed. Without settings, neither
    static void bring(QWindow& window); // shown, and in front of the others, as large as it was
};

} // namespace updraft::quick_style
