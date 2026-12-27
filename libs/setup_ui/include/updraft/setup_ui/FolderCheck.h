// +--------------------------------------------------------------------------------------------------+
// | File:        FolderCheck.h                                                                       |
// | Description: Whether something can be installed in a folder, which need not be there yet.        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/setup_ui/Export.h"

#include <QString>

#include <string>

namespace updraft::setup_ui
{

// Whether something can be installed in a folder, which need not be there yet.
class UPDRAFT_SETUP_UI_EXPORT FolderCheck
{
public:
    // `needed` bytes; `asOthers`: administrator rights come later, or nothing is written, so who may write there isn't
    // known.
    FolderCheck(const QString& path, qint64 needed, bool asOthers);

    QString problem() const { return m_problem; } // "" = it can

    QString space() const;

private:
    QString judge(const std::string& path, bool asOthers) const;
    qint64 m_needed;
    qint64 m_free = -1;
    QString m_problem;
};

} // namespace updraft::setup_ui
