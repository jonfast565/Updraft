#include "Remover.h"

#include "Calls.h"

#include "updraft/plain_setup/SetupList.h"

namespace updraft::plain_setup
{

Remover::Remover(WinDisk& disk)
    : m_disk(disk),
      m_self(Calls::programFile()),
      m_folder(m_self.substr(0, m_self.rfind('\\')))
{}

bool Remover::moveOut()
{
    const std::string above = m_folder.substr(0, m_folder.rfind('\\'));
    for (int i = 1; i < 100; ++i)
    {
        const std::string aside = above + "\\~removed" + std::to_string(i) + ".tmp";
        if (m_disk.kind(aside) == SetupDisk::Kind::Nothing)
        {
            m_aside = m_disk.move(m_self, aside) ? aside : std::string();
            break;
        }
    }

    if (!m_aside.empty())
    {
        m_disk.removeLater(m_aside);
    }

    return !m_aside.empty();
}

void Remover::moveBack()
{
    if (!m_aside.empty())
    {
        m_disk.move(m_aside, m_self); // Windows finds nothing to delete then
    }
}

bool Remover::goOnAsCopy(bool silent) const
{
    char folder[MAX_PATH] = "";

    GetTempPathA(sizeof folder, folder);

    const std::string copy = std::string(folder) + "UPDPLAIN.EXE";
    std::string line = "\"" + copy + "\" " + (silent ? "/S " : "") + "/from=" + Calls::ansi(m_folder);
    STARTUPINFOA how = {};
    PROCESS_INFORMATION made = {};
    how.cb = sizeof how;

    // Not in the folder itself: nobody can remove the one a program is in
    if (!CopyFileA(Calls::ansi(m_self).c_str(), copy.c_str(), FALSE) ||
        !CreateProcessA(copy.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, folder, &how, &made))
    {
        return false;
    }

    CloseHandle(made.hThread);
    CloseHandle(made.hProcess);
    return true;
}

void Remover::waitFor(const std::string& folder)
{
    constexpr int kTries = 50;
    const std::string file = Calls::ansi(folder + "\\" + std::string(SetupList::kRemover));
    for (int i = 0; i < kTries; ++i)
    {
        const HANDLE open = CreateFileA(file.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        if (open != INVALID_HANDLE_VALUE)
        {
            CloseHandle(open);
            return;
        }

        Sleep(100);
    }
}

} // namespace updraft::plain_setup
