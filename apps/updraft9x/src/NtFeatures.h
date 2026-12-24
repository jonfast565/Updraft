#pragma once

// There are two clients for old Windows: updraft9x.exe for 95, 98 and Me (UPDRAFT_NT=0), and updraftnt.exe for NT 4 to 8.1
// (UPDRAFT_NT=1), which also uses what only those have. Each such feature has a flag of its own, so a build can leave it out.
// Even in updraftnt.exe nothing newer than Windows 95 is imported: it is looked up while the program runs, because NT 4 lacks
// what 8.1 has.
#ifndef UPDRAFT_NT
#define UPDRAFT_NT 0
#endif
#ifndef UPDRAFT_NT_SCRIPTS       // .cmd, and cmd.exe hands on a script's exit code
#define UPDRAFT_NT_SCRIPTS UPDRAFT_NT
#endif
#ifndef UPDRAFT_NT_JOBS          // 2000: a time limit ends all that an installer started
#define UPDRAFT_NT_JOBS UPDRAFT_NT
#endif
#ifndef UPDRAFT_NT_PERMISSIONS   // 2000: nothing runs from a folder that others can change
#define UPDRAFT_NT_PERMISSIONS UPDRAFT_NT
#endif
#ifndef UPDRAFT_NT_WEB           // 2000 SP3, XP SP1: WinHTTP, so https and proxies with a script
#define UPDRAFT_NT_WEB UPDRAFT_NT
#endif
#ifndef UPDRAFT_NT_SIGNERS       // 2000: who signed an installer (Authenticode)
#define UPDRAFT_NT_SIGNERS UPDRAFT_NT
#endif
#ifndef UPDRAFT_NT_SERVICE       // NT 4: checks every hour, whoever is signed in
#define UPDRAFT_NT_SERVICE UPDRAFT_NT
#endif
#ifndef UPDRAFT_NT_BALLOONS      // 2000: the tray icon says when an update is ready
#define UPDRAFT_NT_BALLOONS UPDRAFT_NT
#endif

// How the client finds the window, to close it before it is replaced.
#define UPDRAFT_WINDOW_CLASS "UpdraftWindow"
#define UPDRAFT_WINDOW_EXIT 120   // IDM_EXIT

#if UPDRAFT_NT
#define UPDRAFT_CLIENT "updraftnt.exe"
#define UPDRAFT_SYSTEMS "Windows NT 4 to 8.1"
#define UPDRAFT_PLATFORM "windowsnt-x86"
#else
#define UPDRAFT_CLIENT "updraft9x.exe"
#define UPDRAFT_SYSTEMS "Windows 95, 98 and Me"
#define UPDRAFT_PLATFORM "windows9x-x86"
#endif
