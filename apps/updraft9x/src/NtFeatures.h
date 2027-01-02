// +--------------------------------------------------------------------------------------------------+
// | File:        NtFeatures.h                                                                        |
// | Description: Build switches for what only the Windows NT client has, apart from the one for      |
// |              Windows 3.1 to Me.                                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

// There are two clients for old Windows: updraft9x.exe for 3.1 to Me (UPDRAFT_NT=0), and updraftnt.exe for NT 3.1 to
// 8.1 (UPDRAFT_NT=1), which also uses what only those have. Each such feature has a flag of its own, so a build can
// leave it out. Nothing newer than NT 3.1 is imported: it is looked up while the program runs (SystemDll, Older.cpp),
// because each lacks what the next one has.
#ifndef UPDRAFT_NT
#define UPDRAFT_NT 0
#endif
#ifndef UPDRAFT_NT_SCRIPTS // .cmd, and cmd.exe hands on a script's exit code
#define UPDRAFT_NT_SCRIPTS UPDRAFT_NT
#endif
#ifndef UPDRAFT_NT_JOBS // 2000: a time limit ends all that an installer started
#define UPDRAFT_NT_JOBS UPDRAFT_NT
#endif
#ifndef UPDRAFT_NT_PERMISSIONS // 2000: nothing runs from a folder that others can change
#define UPDRAFT_NT_PERMISSIONS UPDRAFT_NT
#endif
#ifndef UPDRAFT_NT_WEB // 2000 SP3, XP SP1: WinHTTP, so https and proxies with a script
#define UPDRAFT_NT_WEB UPDRAFT_NT
#endif
#ifndef UPDRAFT_NT_SIGNERS // 2000: who signed an installer (Authenticode)
#define UPDRAFT_NT_SIGNERS UPDRAFT_NT
#endif
#ifndef UPDRAFT_NT_SERVICE // NT 4: checks every hour, whoever is signed in
#define UPDRAFT_NT_SERVICE UPDRAFT_NT
#endif
#ifndef UPDRAFT_NT_BALLOONS // 2000: the tray icon says when an update is ready
#define UPDRAFT_NT_BALLOONS UPDRAFT_NT
#endif

// Windows 3.1 runs the same three programs through small 16-bit ones that lie beside them (win16/): it starts no
// others.
#ifndef UPDRAFT_WINDOWS31
#define UPDRAFT_WINDOWS31 (!UPDRAFT_NT)
#endif
#define UPDRAFT_CLIENT31 "updraft3.exe"
#define UPDRAFT_WINDOW31 "updrwin3.exe"
#define UPDRAFT_REMOVER31 "uninst3.exe"
#define UPDRAFT_KEEPER31 "updkeep3.exe"

// How the client finds the window, to close it before it is replaced.
#define UPDRAFT_WINDOW_CLASS "UpdraftWindow"
#define UPDRAFT_KEEPER_CLASS "UpdraftKeeper"
#define UPDRAFT_WINDOW_EXIT 120   // IDM_EXIT
#define UPDRAFT_KEEPER_RESTART (WM_APP + 1)   // to the keeper: restart Windows

#if UPDRAFT_NT
#define UPDRAFT_CLIENT "updraftnt.exe"
#define UPDRAFT_SYSTEMS "Windows NT 3.1 to 8.1"
#define UPDRAFT_PLATFORM "windowsnt-x86"
#else
#define UPDRAFT_CLIENT "updraft9x.exe"
#define UPDRAFT_SYSTEMS "Windows 3.1, 95, 98 and Me"
#define UPDRAFT_PLATFORM "windows9x-x86"
#endif
