# One step on the disk, and the system's version: a class for each way, built where it belongs (src/system/Disk.h).
if(WIN32)
  set(_system src/system/WindowsAtomicFile.cpp src/system/WindowsDisk.cpp src/system/WindowsSource.cpp src/system/WindowsVersion.cpp)
else()
  set(_system src/system/PosixAtomicFile.cpp src/system/PosixDisk.cpp src/system/PosixSource.cpp)
  if(APPLE)
    list(APPEND _system src/system/MacVersion.cpp)
  else()
    list(APPEND _system src/system/UnixVersion.cpp)
  endif()
endif()
updraft_add_library(uds_runtime STATIC_TWIN
  SOURCES ${_system} src/system/Disk.cpp src/system/FileSource.cpp src/system/VersionSource.cpp src/SystemContext.cpp src/AtomicFile.cpp src/Files.cpp src/Place.cpp src/FileUndo.cpp src/Undo.cpp src/Journal.cpp src/OpEnv.cpp src/PackagedFiles.cpp
          src/OpRegistry.cpp src/OpsCore.cpp src/OpsFile.cpp src/Paths.cpp src/Placer.cpp src/OpsText.cpp src/IniText.cpp src/JsonPath.cpp src/Command.cpp src/OpsProc.cpp src/Run.cpp src/EnvBackend.cpp src/OpsEnvVars.cpp src/PosixSnippetBackend.cpp src/Snippets.cpp src/EnvSnippet.cpp src/OpsRegistry.cpp src/Reg.cpp src/OpsSystem.cpp src/OpsServices.cpp src/Svc.cpp src/AssocNames.cpp src/MimeApps.cpp src/OpsFileAssoc.cpp src/EnvWindows.cpp src/WindowsRegistryEnvBackend.cpp src/OpsPlatform.cpp src/Shortcut.cpp src/SystemRules.cpp src/FileRegistry.cpp src/Registry.cpp src/JournaledFile.cpp src/LaunchServices.cpp src/SystemCommand.cpp src/WindowsShell.cpp src/Interpreter.cpp src/Replayer.cpp src/Uninstall.cpp src/Prerequisites.cpp src/SystemProbe.cpp src/MacApplication.cpp
  PUBLIC_LIBS Updraft::uds_lang
  PRIVATE_LIBS Updraft::mac_apps)

# Native macOS LaunchServices (file associations / default apps)
if(APPLE)
  set_source_files_properties(src/PlatformMac.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
  target_sources(updraft_uds_runtime PRIVATE src/PlatformMac.mm)   # the static one takes its objects
  foreach(t updraft_uds_runtime updraft_uds_runtime_static)
    target_link_libraries(${t} PRIVATE "-framework AppKit" "-framework UniformTypeIdentifiers")
  endforeach()
endif()

# Native Windows support (real registry, .lnk shortcuts, SCM). Off by default; see the top-level option.
if(UPDRAFT_WINDOWS_SUPPORT AND WIN32)
  foreach(t updraft_uds_runtime updraft_uds_runtime_static)
    target_sources(${t} PRIVATE src/NativeRegistry.cpp src/RegistryWin.cpp src/PlatformWin.cpp)
    target_compile_definitions(${t} PRIVATE UPDRAFT_WINDOWS_SUPPORT)
    target_link_libraries(${t} PRIVATE ole32 shell32 advapi32)
  endforeach()
endif()
