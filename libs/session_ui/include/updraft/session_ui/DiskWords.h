// +--------------------------------------------------------------------------------------------------+
// | File:        DiskWords.h                                                                         |
// | Description: The words for files of a machine and for what is done with them.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/files/Listed.h"
#include "updraft/session_ui/Export.h"

#include <QCoreApplication>
#include <QString>

namespace updraft::fleet_ui
{

// The words for files of a machine and for what is done with them. A name from a machine is shown with what is
// invisible in it, and never as markup.
class UPDRAFT_SESSION_UI_EXPORT DiskWords
{
    Q_DECLARE_TR_FUNCTIONS(DiskWords)
public:
    static QString reason(const QString& code);           // a sentence, "" for "", the code itself when it is unknown
    static QString closed(const std::string& why);        // of PrivateScripts::letter
    static QString place(const std::string& place);       // of files::Places: "Programs"
    static QString title(const files::Listed& operation); // "Copy report.pdf and 2 more to /srv"
    static QString line(const files::Listed& operation);  // "12 MiB of 40 MiB, 3 MiB a second, about 0:09 left"
    static int tone(const files::Listed& operation);
    static QString amount(std::uint64_t items, std::uint64_t bytes); // "1,204 files, 3.2 GiB"
    static QString shown(const std::string& text);                   // a name or a path
    static QString root(const std::string& path);                    // where looking around begins

private:
    static QString running(const files::Listed& operation);
};

} // namespace updraft::fleet_ui
