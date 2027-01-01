#include "WindowsAtomicFile.h"
#include "updraft/base/Place.h"

#include <windows.h>
#include <aclapi.h>
#include <sddl.h>

namespace updraft::uds
{

using base::Place;

WindowsAtomicFile::WindowsAtomicFile(const std::string& path, Link link, bool shut)
    : AtomicFile(path, link)
{
    m_temp = m_final + tempSuffix();

    const int mode = Files::modeOf(m_final);

    m_mode = mode >= 0 ? mode : 0666;

    if (m_why = Place::refusal(m_final); !m_why.empty())
    {
        return;
    }

    if (shut && !makeShut(m_temp))
    {
        m_why = "it can't be made";
        return;
    }

    m_out.open(base::Fs::path(m_temp), std::ios::binary | std::ios::trunc);
    m_open = bool(m_out);
}

WindowsAtomicFile::~WindowsAtomicFile()
{
    cancel();
}

bool WindowsAtomicFile::replacesReadOnly() const
{
    return exists(m_final) && (targetStatus(m_final).permissions() & fs::perms::owner_write) == fs::perms::none;
}

bool WindowsAtomicFile::write(std::string_view data)
{
    m_out.write(data.data(), std::streamsize(data.size()));
    return bool(m_out);
}

bool WindowsAtomicFile::makeShut(const std::string& file)
{
    SECURITY_ATTRIBUTES who{ sizeof who, nullptr, FALSE };

    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(A;;FA;;;SY)(A;;FA;;;BA)(A;;FA;;;OW)",
                                                              SDDL_REVISION_1, &who.lpSecurityDescriptor, nullptr))
    {
        return false;
    }

    const HANDLE handle =
        CreateFileW(base::Fs::path(file).c_str(), GENERIC_WRITE, 0, &who, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);

    LocalFree(who.lpSecurityDescriptor);

    if (handle == INVALID_HANDLE_VALUE)
    {
        return false;
    }

    CloseHandle(handle);
    return true;
}

bool WindowsAtomicFile::takeFoldersRights(const std::string& file)
{
    ACL none{};
    std::wstring name = base::Fs::path(file).wstring();

    return InitializeAcl(&none, sizeof none, ACL_REVISION) &&
           SetNamedSecurityInfoW(name.data(), SE_FILE_OBJECT,
                                 DACL_SECURITY_INFORMATION | UNPROTECTED_DACL_SECURITY_INFORMATION, nullptr, nullptr,
                                 &none, nullptr) == ERROR_SUCCESS;
}

bool WindowsAtomicFile::giveLabel(const std::string& file, const std::string& sddl)
{
    PSECURITY_DESCRIPTOR sd = nullptr;

    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(base::Fs::path(sddl).c_str(), SDDL_REVISION_1, &sd,
                                                              nullptr))
    {
        return false;
    }

    const std::wstring name = base::Fs::path(file).wstring();

    // Another owner than oneself takes a privilege: without it the access list alone has to do.
    const bool ok = SetFileSecurityW(name.c_str(), OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION, sd) ||
                    SetFileSecurityW(name.c_str(), DACL_SECURITY_INFORMATION, sd);

    LocalFree(sd);
    return ok;
}

bool WindowsAtomicFile::commit()
{
    if (!m_open)
    {
        return false;
    }

    m_out.close();

    bool ok = bool(m_out);

    m_open = false;

    std::error_code ec;

    if (ok && m_rights && !m_rights->label.empty() && !giveLabel(m_temp, m_rights->label))
    {
        m_why = "its rights can't be set";
        ok = false;
    }

    if (ok && m_rights && m_rights->label.empty() && !takeFoldersRights(m_temp))
    {
        m_why = "its rights can't be set";
        ok = false;
    }

    if (ok)
    {
        fs::rename(base::Fs::path(m_temp), base::Fs::path(m_final), ec);
    }

    if (ok && !ec)
    {
        Files::setMode(m_final, m_mode);
    }

    if (ok && !ec)
    {
        return true;
    }

    if (ec)
    {
        m_why = ec.message();
    }

    fs::remove(base::Fs::path(m_temp), ec);
    return false;
}

void WindowsAtomicFile::cancel()
{
    if (!m_open)
    {
        return;
    }

    m_open = false;
    m_out.close();

    std::error_code ec;

    fs::remove(base::Fs::path(m_temp), ec);
}

} // namespace updraft::uds
