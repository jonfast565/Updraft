// +--------------------------------------------------------------------------------------------------+
// | File:        DiskMay.h                                                                           |
// | Description: Why something can't be done with what is ticked or in the folder that is shown; ""  |
// |              when it can.                                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "DiskHost.h"

#include <QCoreApplication>
#include <QString>

#include <string>
#include <vector>

namespace updraft::fleet_ui
{

// Why something can't be done with what is ticked or in the folder that is shown; "" when it can.
class DiskMay
{
    Q_DECLARE_TR_FUNCTIONS(updraft::fleet_ui::DiskMay)
public:
    explicit DiskMay(const DiskHost& host)
        : m_host(host)
    {}

    QString whyNotGet() const;
    QString whyNotDownload() const; // the chosen one, whatever is ticked
    QString whyNotChange() const;   // anything at all
    QString whyNotPut() const;
    QString whyNotTake() const;
    QString whyNotRename() const;
    QString whyNotCopyHere(const std::vector<std::string>& carried) const;

private:
    static bool sameNames(const std::vector<files::Entry>& some);
    QString whyNotHave(const std::vector<files::Entry>& some) const;

    const DiskHost& m_host;
};

} // namespace updraft::fleet_ui
