#include "ServiceWin.h"

#include "ScCloser.h"
#include "updraft/base/ServiceHost.h"

#include <windows.h>
#include <objbase.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <filesystem>
#include <memory>
#include <type_traits>

bool ServiceWin::begin(std::function<void()> stop, std::string* err)
{
    return updraft::base::ServiceHost::begin(std::move(stop), err);
}

void ServiceWin::end(int exitCode)
{
    updraft::base::ServiceHost::end(exitCode);
}

namespace
{

using ScHandle = std::unique_ptr<std::remove_pointer_t<SC_HANDLE>, ScCloser>;

// Restart after 5 s, 30 s, then every minute; the failure count resets after a day.
void restartOnFailure(SC_HANDLE service)
{
    SC_ACTION actions[] =
    {
        {
            SC_ACTION_RESTART,
            5000
        },
        {
            SC_ACTION_RESTART,
            30000
        },
        {
            SC_ACTION_RESTART,
            60000
        }
    };

    SERVICE_FAILURE_ACTIONSW f{};
    f.dwResetPeriod = 86400;
    f.cActions = DWORD(std::size(actions));
    f.lpsaActions = actions;

    ChangeServiceConfig2W(service, SERVICE_CONFIG_FAILURE_ACTIONS, &f);
}

void stopAndWait(SC_HANDLE service)
{
    SERVICE_STATUS st{};

    if (!ControlService(service, SERVICE_CONTROL_STOP, &st))
    {
        return;
    }

    for (int i = 0; i < 30 && QueryServiceStatus(service, &st) && st.dwCurrentState != SERVICE_STOPPED; ++i)
    {
        Sleep(500);
    }
}

}

std::wstring ServiceWin::wide(const std::string& utf8)
{
    if (utf8.empty())
    {
        return {};
    }

    const int n = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), int(utf8.size()), nullptr, 0);
    std::wstring text(size_t(n), L'\0');

    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), int(utf8.size()), text.data(), n);
    return text;
}

bool ServiceWin::fail(std::string* err, const char* what)
{
    if (err)
    {
        *err = std::string(what) + " failed (Windows error " + std::to_string(GetLastError()) + ")";
    }

    return false;
}

bool ServiceWin::install(const std::string& exe, const std::string& config, std::string* err)
{
    ScHandle scm(OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CREATE_SERVICE | SC_MANAGER_CONNECT));

    if (!scm)
    {
        return fail(err, "opening the Service Control Manager (run elevated)");
    }

    const std::wstring cmd = L"\"" + wide(exe) + L"\" --config \"" + wide(config) + L"\" --service";
    ScHandle handle(CreateServiceW(scm.get(), kName, L"Updraft agent", SERVICE_ALL_ACCESS, SERVICE_WIN32_OWN_PROCESS,
                                   SERVICE_AUTO_START, SERVICE_ERROR_NORMAL, cmd.c_str(), nullptr, nullptr, nullptr,
                                   nullptr, nullptr));

    if (!handle && GetLastError() == ERROR_SERVICE_EXISTS)
    {
        handle.reset(OpenServiceW(scm.get(), kName, SERVICE_ALL_ACCESS));

        if (handle && !ChangeServiceConfigW(handle.get(), SERVICE_NO_CHANGE, SERVICE_AUTO_START, SERVICE_NO_CHANGE,
                                            cmd.c_str(), nullptr, nullptr, nullptr, nullptr, nullptr, L"Updraft agent"))
        {
            return fail(err, "updating the service");
        }

        if (handle)
        {
            stopAndWait(handle.get());
        }
    }

    if (!handle)
    {
        return fail(err, "creating the service");
    }

    SERVICE_DESCRIPTIONW d
    {
        const_cast<wchar_t*>(
        L"Keeps this machine's software up to date and reports to its fleet")
    };

    ChangeServiceConfig2W(handle.get(), SERVICE_CONFIG_DESCRIPTION, &d);
    restartOnFailure(handle.get());

    if (!StartServiceW(handle.get(), 0, nullptr) && GetLastError() != ERROR_SERVICE_ALREADY_RUNNING)
    {
        return fail(err, "starting the service");
    }

    return registerTrayApp(exe, err);
}

bool ServiceWin::uninstall(std::string* err)
{
    ScHandle scm(OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT));

    if (!scm)
    {
        return fail(err, "opening the Service Control Manager (run elevated)");
    }

    unregisterTrayApp();

    ScHandle handle(OpenServiceW(scm.get(), kName, SERVICE_STOP | SERVICE_QUERY_STATUS | DELETE));

    if (!handle)
    {
        return GetLastError() == ERROR_SERVICE_DOES_NOT_EXIST ? true : fail(err, "opening the service");
    }

    stopAndWait(handle.get());
    return DeleteService(handle.get()) || GetLastError() == ERROR_SERVICE_MARKED_FOR_DELETE
               ? true
               : fail(err, "deleting the service");
}

namespace
{

constexpr const wchar_t* kRunKey = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr const wchar_t* kTrayValue = L"Updraft";

}

std::filesystem::path ServiceWin::startMenuShortcut()
{
    PWSTR dir = nullptr;

    if (FAILED(SHGetKnownFolderPath(FOLDERID_CommonPrograms, 0, nullptr, &dir)))
    {
        return {};
    }

    std::filesystem::path text = std::filesystem::path(dir) / L"Updraft.lnk";

    CoTaskMemFree(dir);
    return text;
}

// Updraft.lnk opens the tray app's window; a running one shows itself instead of starting twice.
bool ServiceWin::writeShortcut(const std::filesystem::path& target, const std::filesystem::path& lnk)
{
    const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IShellLinkW* link = nullptr;
    bool ok = SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link)));

    if (ok)
    {
        link->SetPath(target.c_str());
        link->SetArguments(L"--show");
        link->SetWorkingDirectory(target.parent_path().c_str());
        link->SetDescription(L"Updraft");

        IPersistFile* file = nullptr;

        ok = SUCCEEDED(link->QueryInterface(IID_PPV_ARGS(&file))) && SUCCEEDED(file->Save(lnk.c_str(), TRUE));

        if (file)
        {
            file->Release();
        }

        link->Release();
    }

    if (SUCCEEDED(init))
    {
        CoUninitialize();
    }

    return ok;
}

bool ServiceWin::registerTrayApp(const std::string& agentExe, std::string* err)
{
    const auto tray = (std::filesystem::path(wide(agentExe)).parent_path() / L"updraft.exe")
                          .make_preferred(); // Windows' own programs read it

    if (!std::filesystem::exists(tray))
    {
        return true; // an agent-only install
    }

    const std::wstring value = L"\"" + tray.wstring() + L"\"";
    if (RegSetKeyValueW(HKEY_LOCAL_MACHINE, kRunKey, kTrayValue, REG_SZ, value.c_str(),
                        DWORD((value.size() + 1) * sizeof(wchar_t))) != ERROR_SUCCESS)
    {
        return fail(err, "registering the tray app to start at logon");
    }

    const std::filesystem::path lnk = startMenuShortcut();
    if (lnk.empty() || !writeShortcut(tray, lnk))
    {
        return fail(err, "writing the Start menu shortcut");
    }

    return true;
}

void ServiceWin::unregisterTrayApp()
{
    RegDeleteKeyValueW(HKEY_LOCAL_MACHINE, kRunKey, kTrayValue);

    std::error_code ec;
    if (const auto lnk = startMenuShortcut(); !lnk.empty())
    {
        std::filesystem::remove(lnk, ec);
    }
}
