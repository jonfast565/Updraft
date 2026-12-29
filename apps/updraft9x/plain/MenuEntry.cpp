#include "MenuEntry.h"

#include "Calls.h"
#include "RegKey.h"

#include "updraft/base/Text.h"

namespace updraft::plain_setup
{

MenuEntry::MenuEntry(const std::string& name)
    : m_file(menu())
{
    if (!m_file.empty())
    {
        m_file += "\\" + name + ".lnk";
    }
}

std::string MenuEntry::menu()
{
    const std::string path = "Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Shell Folders";

    return Calls::isNt() ? RegKey(HKEY_LOCAL_MACHINE, path, KEY_READ).text("Common Programs")
                         : RegKey(HKEY_CURRENT_USER, path, KEY_READ).text("Programs"); // the same for all, usually
}

template <typename Link>
Link* MenuEntry::open(REFIID id)
{
    void* out = nullptr;

    CoInitialize(nullptr); // may be there already
    return SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, id, &out))
               ? static_cast<Link*>(out)
               : nullptr;
}

template <typename Link>
IPersistFile* MenuEntry::fileOf(Link* link)
{
    void* out = nullptr;

    return SUCCEEDED(link->QueryInterface(IID_IPersistFile, &out)) ? static_cast<IPersistFile*>(out) : nullptr;
}

bool MenuEntry::save(IPersistFile* file) const
{
    const bool isSaved = file && SUCCEEDED(file->Save(Calls::wide(m_file).c_str(), TRUE));

    if (file)
    {
        file->Release();
    }

    return isSaved;
}

bool MenuEntry::make(const std::string& program, const std::string& folder) const
{
    if (m_file.empty())
    {
        return false;
    }

    if (Calls::isNt())
    {
        auto* link = open<IShellLinkW>(IID_IShellLinkW);
        const bool isMade = link && SUCCEEDED(link->SetPath(Calls::wide(program).c_str())) &&
                            SUCCEEDED(link->SetWorkingDirectory(Calls::wide(folder).c_str())) && save(fileOf(link));

        if (link)
        {
            link->Release();
        }

        return isMade;
    }

    auto* link = open<IShellLinkA>(IID_IShellLinkA);
    const bool isMade = link && SUCCEEDED(link->SetPath(Calls::ansi(program).c_str())) &&
                        SUCCEEDED(link->SetWorkingDirectory(Calls::ansi(folder).c_str())) && save(fileOf(link));

    if (link)
    {
        link->Release();
    }

    return isMade;
}

std::string MenuEntry::target() const
{
    std::string out;

    if (!Calls::isNt())
    {
        return out;
    }

    if (auto* link = open<IShellLinkW>(IID_IShellLinkW))
    {
        IPersistFile* file = fileOf(link);

        wchar_t path[MAX_PATH] = L"";
        if (file && SUCCEEDED(file->Load(Calls::wide(m_file).c_str(), STGM_READ)) &&
            SUCCEEDED(link->GetPath(path, MAX_PATH, nullptr, SLGP_RAWPATH)))
        {
            out = Calls::utf8(path);
        }

        if (file)
        {
            file->Release();
        }

        link->Release();
    }

    return out;
}

void MenuEntry::remove(const std::string& folder) const
{
    const std::string leads = base::Text::lower(target());
    if (m_file.empty() || (!leads.empty() && !leads.starts_with(base::Text::lower(folder + "\\"))))
    {
        return;
    }

    Calls::one(DeleteFileW, DeleteFileA, m_file);
}

} // namespace updraft::plain_setup
