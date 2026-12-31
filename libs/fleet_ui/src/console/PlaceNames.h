// +--------------------------------------------------------------------------------------------------+
// | File:        PlaceNames.h                                                                        |
// | Description: What each page of the console is called elsewhere: in the help, in a link to it,    |
// |              and before anybody is signed in.                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <QString>

namespace updraft::fleet_ui
{

class ConsoleDesk;

// What each page of the console is called elsewhere: in the help, in a link to it, and before anybody is signed in.
class PlaceNames
{
public:
    // As help::HelpPages has it: the page, or the view of it that is open. Nobody signed in: how to begin.
    static QString helpPage(ConsoleDesk& desk);
    static QString signInWords(int place);      // on a page that has nothing to show yet
    static int ofAction(const QString& action); // "page:machines"; -1 for anything else
};

} // namespace updraft::fleet_ui
