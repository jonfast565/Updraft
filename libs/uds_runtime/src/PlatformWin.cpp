// Native Windows shortcut (.lnk) creation. Compiled only with -DUPDRAFT_WINDOWS_SUPPORT=ON on Windows.
#include "Platform.h"

#include <QDir>
#include <QtCore/qt_windows.h>
#include <shlobj.h>

namespace updraft::uds {

void notifyAssociationsChanged()
{
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);   // untested: Windows-only. Explorer refreshes icons and "Open with".
}

void broadcastEnvironmentChange()
{
    DWORD_PTR result = 0;   // untested: Windows-only. Lets Explorer and new processes pick up PATH changes without a logoff.
    SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, reinterpret_cast<LPARAM>(L"Environment"), SMTO_ABORTIFHUNG, 5000, &result);
}

bool writeWindowsShortcut(const QString &lnk, const QString &target, const QString &args, const QString &icon,
                          const QString &description, const QString &workDir, QString *err)
{
    const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IShellLinkW *link = nullptr;
    IPersistFile *file = nullptr;
    bool ok = false;
    if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, reinterpret_cast<void **>(&link)))) {
        link->SetPath(QDir::toNativeSeparators(target).toStdWString().c_str());
        if (!args.isEmpty()) link->SetArguments(args.toStdWString().c_str());
        if (!description.isEmpty()) link->SetDescription(description.toStdWString().c_str());
        if (!icon.isEmpty()) link->SetIconLocation(QDir::toNativeSeparators(icon).toStdWString().c_str(), 0);
        if (!workDir.isEmpty()) link->SetWorkingDirectory(QDir::toNativeSeparators(workDir).toStdWString().c_str());
        if (SUCCEEDED(link->QueryInterface(IID_IPersistFile, reinterpret_cast<void **>(&file)))) {
            ok = SUCCEEDED(file->Save(QDir::toNativeSeparators(lnk).toStdWString().c_str(), TRUE));
            file->Release();
        }
        link->Release();
    }
    if (SUCCEEDED(init)) CoUninitialize();
    if (!ok && err) *err = QStringLiteral("cannot create shortcut %1").arg(lnk);
    return ok;
}

} // namespace updraft::uds
