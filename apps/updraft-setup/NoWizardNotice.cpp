#include "NoWizardNotice.h"

#include "updraft/base/Text.h"

#if defined(UPDRAFT_SETUP_CLI_ONLY) && defined(_WIN32)
#include <windows.h>
#include <tlhelp32.h>
#endif
#ifndef UPDRAFT_SETUP_CLI_ONLY
#include <QApplication>
#include <QtQml/qqmlregistration.h>
#endif

using namespace updraft;
#if defined(UPDRAFT_SETUP_CLI_ONLY) && defined(_WIN32)
void NoWizardNotice::show(const std::string& msg)
{
    if (!startedByExplorer())
    {
        return;
    }

    const std::u16string text = base::Text::toUtf16(msg);

    MessageBoxW(nullptr, reinterpret_cast<const wchar_t*>(text.c_str()), L"Updraft Setup", MB_OK | MB_ICONINFORMATION);
}

bool NoWizardNotice::startedByExplorer()
{
    const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);

    if (snap == INVALID_HANDLE_VALUE)
    {
        return false;
    }

    const DWORD parent = entry(snap, GetCurrentProcessId()).th32ParentProcessID;
    const bool explorer = parent != 0 && _wcsicmp(entry(snap, parent).szExeFile, L"explorer.exe") == 0;

    CloseHandle(snap);
    return explorer;
}

PROCESSENTRY32W NoWizardNotice::entry(HANDLE snap, DWORD pid)
{
    PROCESSENTRY32W e{};
    e.dwSize = sizeof e;

    for (BOOL ok = Process32FirstW(snap, &e); ok; ok = Process32NextW(snap, &e))
    {
        if (e.th32ProcessID == pid)
        {
            return e;
        }
    }

    return PROCESSENTRY32W{ sizeof(PROCESSENTRY32W) };
}

#endif
