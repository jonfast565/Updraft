#include "Job.h"

#include "Calls.h"
#include "WinPlace.h"

#include "updraft/base/Text.h"

namespace updraft::plain_setup
{

Job::Job(const Arguments& arguments)
    : m_source(Calls::programFile()),
      m_remover(m_disk)
{
    m_payload = SetupPayload::find(m_source, &m_problem);

    if (m_problem.empty() && arguments.wrong)
    {
        m_problem = "It knows /S (ask nothing) and, at the end, /D=FOLDER.";
    }

    if (m_problem.empty() && !WinPlace::isAdministrator())
    {
        m_problem = "This needs an administrator.";
    }

    if (m_problem.empty() && !isAlone())
    {
        m_problem = "Another installer is working. Try again when it is done.";
    }

    if (m_problem.empty())
    {
        m_payload ? startInstalling(arguments) : startRemoving(arguments);
    }
}

bool Job::isAlone()
{
    const char* name = Calls::isNt() && (GetVersion() & 0xff) >= 5 ? "Global\\UpdraftPlainSetup" : "UpdraftPlainSetup";
    const HANDLE mutex = CreateMutexA(nullptr, FALSE, name); // goes with the program

    return mutex && GetLastError() != ERROR_ALREADY_EXISTS;
}

void Job::startInstalling(const Arguments& arguments)
{
    const SetupList& list = m_payload->list();

    if (m_problem = WinPlace::refusal(list.system); !m_problem.empty())
    {
        return;
    }

    for (const SetupList::File& file : list.files)
    {
        if (!Calls::isShown(file.path))
        {
            m_problem = "This Windows can't write the name " + file.path;
            return;
        }
    }

    WinGround ground(list);
    const std::string there = ground.installed(list.id);
    const auto present = there.empty() ? std::nullopt : SetupRun(m_disk, ground, {}).present(there);
    if (present && present->id == list.id)
    {
        m_present = present;
        m_folder = there; // two copies would share one entry in Windows' list
        return;
    }

    m_folder = arguments.folder.empty() ? WinPlace::folder(list) : arguments.folder;
}

void Job::startRemoving(const Arguments& arguments)
{
    const bool isCopy = !Calls::isNt() && !arguments.from.empty();

    m_folder = isCopy ? arguments.from : m_remover.folder();
    m_source.close();

    if (isCopy)
    {
        Remover::waitFor(m_folder);
        m_disk.removeLater(Calls::programFile());
    }

    const SetupList none;
    WinGround ground(none);

    m_present = SetupRun(m_disk, ground, {}).present(m_folder);

    if (!m_present)
    {
        m_problem = "The list of its files is missing or damaged.";
    }
}

std::string Job::folderProblem(const std::string& folder) const
{
    if (std::string why = WinDisk::folderProblem(folder); !why.empty())
    {
        return why;
    }

    const std::string usual = WinPlace::folder(list());
    if (base::Text::lower(folder) == base::Text::lower(usual.substr(0, usual.rfind('\\'))))
    {
        return "Choose a folder of its own.";
    }

    WinGround ground(list());
    WinDisk disk;

    return SetupRun(disk, ground, {}).refusal(list(), folder);
}

SetupRun::End Job::run(const std::string& folder, SetupRun::Progress progress)
{
    WinGround ground(list());
    SetupRun run(m_disk, ground, std::move(progress));
    SetupRun::End end = SetupRun::End::Failed;

    if (installs())
    {
        m_problem = folderProblem(folder);

        // The folders above it: the core makes the last one only
        const std::string above = base::Text::replaceAll(folder.substr(3), "\\", "/");
        const std::size_t slash = above.rfind('/');
        if (m_problem.empty() && slash != std::string::npos &&
            !m_disk.makeFolders(folder.substr(0, 2), above.substr(0, slash), nullptr))
        {
            m_problem = "Can't make the folder " + folder;
        }

        if (!m_problem.empty())
        {
            return end;
        }

        end = run.install(*m_payload, m_source, folder);
    }
    else
    {
        if (Calls::isNt() && !m_remover.moveOut())
        {
            m_problem = "Can't write to " + folder;
            return end;
        }

        end = run.remove(folder);

        if (end == SetupRun::End::Failed)
        {
            m_remover.moveBack();
        }
    }

    m_problem = run.why();
    return end;
}

} // namespace updraft::plain_setup
