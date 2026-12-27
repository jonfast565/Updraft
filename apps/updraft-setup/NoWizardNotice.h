// +--------------------------------------------------------------------------------------------------+
// | File:        NoWizardNotice.h                                                                    |
// | Description: Double-clicked, the stub's console closes as it exits: say it in a message box      |
// |              instead.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#if defined(UPDRAFT_SETUP_CLI_ONLY) && defined(_WIN32)
#include <windows.h>
#include <tlhelp32.h>
#endif
#ifndef UPDRAFT_SETUP_CLI_ONLY
#include <QApplication>
#endif
#include <string>
#ifndef UPDRAFT_SETUP_CLI_ONLY
#include <QtQml/qqmlregistration.h>
#endif

#if defined(UPDRAFT_SETUP_CLI_ONLY) && defined(_WIN32)
// Double-clicked, the stub's console closes as it exits: say it in a message box instead. Only when Explorer started
// it: a shell shows stderr, and a service, task or test harness may have nobody to close a box.
struct NoWizardNotice
{
    static void show(const std::string& msg);

    static bool startedByExplorer();

    static PROCESSENTRY32W entry(HANDLE snap, DWORD pid);
};

#endif
