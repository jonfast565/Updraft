// +--------------------------------------------------------------------------------------------------+
// | File:        Setup.h                                                                             |
// | Description: The setup program beside this app, which opens a product's own setup to change what |
// |              is installed.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ui/Export.h"

#include <QString>

namespace updraft::ui
{

// The setup program beside this app, which opens a product's own setup to change what is installed. It asks for
// administrator rights itself when it needs them.
class UPDRAFT_UI_EXPORT Setup
{
public:
    static QString program();               // "" when it is not installed
    static void use(const QString& path);   // instead of the one beside this app, for tests
    static bool change(const QString& dir); // false when it did not start
};

} // namespace updraft::ui
