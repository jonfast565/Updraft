// +--------------------------------------------------------------------------------------------------+
// | File:        Asker.h                                                                             |
// | Description: Watches for a check that is due, in a client that stays (legacy::Watch).            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Cli.h"
#include "updraft/legacy/Watch.h"
#include "Win9xHost.h"

#include <functional>
#include <string>

namespace updraft::win9x
{

// Watches for a check that is due, in a client that stays (legacy::Watch). It holds the lock only for each question, so
// that other clients get their turn, and the checks are theirs.
class Asker
{
public:
    explicit Asker(const std::string& folder)
        : m_folder(folder),
          m_cli(m_host, folder),
          m_watch(m_host, m_cli)
    {}

    bool wants(const std::function<bool()>& goesOn);

    void checked() { m_watch.checked(); }

    bool isOff() const { return m_watch.isOff(); }

    // For a client that ends when there is news: what led to the last check is kept in a file.
    void recall();
    void keep();

private:
    std::string file() const { return m_folder + "\\told.txt"; }

    std::string m_folder;
    Win9xHost m_host;
    legacy::Cli m_cli;
    legacy::Watch m_watch;
};

} // namespace updraft::win9x
