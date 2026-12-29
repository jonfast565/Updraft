// +--------------------------------------------------------------------------------------------------+
// | File:        Job.h                                                                               |
// | Description: What this run of the program does: installs what it carries, or, without anything,  |
// |              removes the product in whose folder it is.                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Arguments.h"
#include "Remover.h"
#include "WinDisk.h"
#include "WinGround.h"
#include "WinSource.h"

#include "updraft/plain_setup/SetupPayload.h"
#include "updraft/plain_setup/SetupRun.h"

#include <optional>
#include <string>

namespace updraft::plain_setup
{

// What this run of the program does: installs what it carries, or, without anything, removes the product in whose
// folder it is.
class Job
{
public:
    explicit Job(const Arguments& arguments);

    const std::string& problem() const { return m_problem; } // why nothing can be done at all

    bool installs() const { return m_payload.has_value(); }

    const SetupList& list() const { return m_payload ? m_payload->list() : *m_present; }

    std::string present() const { return m_present ? m_present->version : std::string(); } // the installed version

    const std::string& folder() const { return m_folder; }

    bool mayChoose() const { return installs() && !m_present; } // the folder

    std::string folderProblem(const std::string& folder) const;
    SetupRun::End run(const std::string& folder, SetupRun::Progress progress);

    const std::string& why() const { return m_problem; } // after run()

private:
    void startInstalling(const Arguments& arguments);
    void startRemoving(const Arguments& arguments);
    static bool isAlone(); // no other setup program of this kind runs

    WinDisk m_disk;
    WinSource m_source;
    Remover m_remover;
    std::optional<SetupPayload> m_payload;
    std::optional<SetupList> m_present;
    std::string m_folder;
    std::string m_problem;
};

} // namespace updraft::plain_setup
