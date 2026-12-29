#include "ProgramGroup.h"

#include "NtSystem.h"
#include "SystemDll.h"

namespace updraft::win9x
{

namespace
{

constexpr const char* kUser = "user32.dll";

template <typename F>
F* of(const char* name)
{
    return SystemDll::find<F>(kUser, name);
}

}

ProgramGroup::ProgramGroup()
{
    const auto begin = of<decltype(::DdeInitializeA)>("DdeInitializeA");
    const auto name = of<decltype(::DdeCreateStringHandleA)>("DdeCreateStringHandleA");
    const auto connect = of<decltype(::DdeConnect)>("DdeConnect");
    const auto drop = of<decltype(::DdeFreeStringHandle)>("DdeFreeStringHandle");

    if (!begin || !name || !connect || !drop ||
        begin(&m_dde, &ProgramGroup::heard, APPCMD_CLIENTONLY, 0) != DMLERR_NO_ERROR)
    {
        return;
    }

    const HSZ manager = name(m_dde, "PROGMAN", CP_WINANSI);

    m_talk = connect(m_dde, manager, manager, nullptr);
    drop(m_dde, manager);
}

ProgramGroup::~ProgramGroup()
{
    const auto leave = of<decltype(::DdeDisconnect)>("DdeDisconnect");
    const auto end = of<decltype(::DdeUninitialize)>("DdeUninitialize");

    if (m_talk && leave)
    {
        leave(m_talk);
    }

    if (m_dde && end)
    {
        end(m_dde);
    }
}

bool ProgramGroup::tell(const std::string& command) const
{
    constexpr DWORD kPatience = 10000;
    const auto say = of<decltype(::DdeClientTransaction)>("DdeClientTransaction");
    std::string text = command;

    return m_talk && say &&
           say(reinterpret_cast<LPBYTE>(text.data()), DWORD(text.size() + 1), m_talk, nullptr, 0, XTYP_EXECUTE,
               kPatience, nullptr) != nullptr;
}

// It has another name where Windows speaks another language.
std::string ProgramGroup::startGroup()
{
    char name[80];

    GetPrivateProfileStringA("Settings", "Startup", "", name, sizeof name, "progman.ini");
    return *name ? name : "StartUp";
}

bool ProgramGroup::leaveStart() const
{
    return tell("[ShowGroup(\"" + startGroup() + "\",2)]") && tell("[DeleteItem(\"Updraft\")]");
}

std::string ProgramGroup::make(const std::string& folder, bool starts)
{
    const ProgramGroup manager;
    const std::string window = folder + "\\" + NtSystem::window();

    const auto item = [&](const std::string& line, const std::string& name)
    {
        manager.tell("[ReplaceItem(\"" + name + "\")]"); // refused when there is none yet
        return manager.tell("[AddItem(\"" + line + "\",\"" + name + "\",,,,,\"" + folder + "\")]");
    };

    manager.leaveStart(); // it need not be there

    if (starts && (!manager.tell("[CreateGroup(\"" + startGroup() + "\")]") ||
                   !manager.tell("[AddItem(\"" + window + " /tray\",\"Updraft\",,,,,\"" + folder + "\",,1)]")))
    {
        return "The Program Manager doesn't answer.";
    }

    const bool made = manager.tell("[CreateGroup(\"Updraft\")]") && manager.tell("[ShowGroup(\"Updraft\",1)]") &&
                      item(window, "Updraft") && item(folder + "\\" + NtSystem::remover(), "Uninstall Updraft");

    return made ? "" : "The Program Manager doesn't answer.";
}

void ProgramGroup::remove()
{
    const ProgramGroup manager;

    manager.leaveStart();
    manager.tell("[DeleteGroup(\"Updraft\")]");
}

} // namespace updraft::win9x
