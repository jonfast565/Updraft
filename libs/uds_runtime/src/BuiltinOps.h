// +--------------------------------------------------------------------------------------------------+
// | File:        BuiltinOps.h                                                                        |
// | Description: Registers the built-in families of script operations, one function each.            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds/OpRegistry.h"

// The built-in op families, one module each (internal; extension libraries register their own modules).
namespace updraft::uds
{

void registerCoreOps(OpRegistry&); // StrCpy, StrCmp, IntOp, Sleep, DetailPrint, MessageBox, IfFileExists
void registerFileOps(
    OpRegistry&); // SetOutPath, File, Delete, RMDir, Rename, CopyFiles, CreateDirectory, Chmod, Symlink
void registerTextOps(OpRegistry&);      // FileWrite, FileReplace, INI, JSON
void registerProcOps(OpRegistry&);      // Exec, ExecWait, ExecCapture, ReadEnvStr
void registerRegistryOps(OpRegistry&);  // WriteReg*, ReadRegStr, DeleteRegValue, DeleteRegKey
void registerSystemOps(OpRegistry&);    // RebootRequired, CheckDiskSpace, OSVersion, IsUserAdmin
void registerServiceOps(OpRegistry&);   // Service*, FirewallAllow/Remove, ScheduledTask/Remove
void registerFileAssocOps(OpRegistry&); // RegisterFileAssoc
void registerPlatformOps(OpRegistry&);  // CreateShortcut, AddUninstallEntry, MacApplication
void registerEnvOps(OpRegistry&);       // EnvSet, EnvDelete, EnvPath*

}
