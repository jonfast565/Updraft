updraft_add_library(uds_runtime STATIC_TWIN
  SOURCES src/SystemContext.cpp src/Files.cpp src/Undo.cpp src/Journal.cpp src/OpEnv.cpp
          src/OpRegistry.cpp src/OpsCore.cpp src/OpsFile.cpp src/OpsText.cpp src/TextEdit.cpp src/OpsProc.cpp src/OpsEnvVars.cpp src/EnvSnippet.cpp src/OpsRegistry.cpp src/OpsSystem.cpp src/OpsServices.cpp src/OpsFileAssoc.cpp src/EnvWindows.cpp src/OpsPlatform.cpp src/SystemRules.cpp src/Registry.cpp src/Platform.cpp src/Interpreter.cpp src/Uninstall.cpp src/Prerequisites.cpp src/SystemProbe.cpp
  PUBLIC_LIBS Updraft::uds_lang Updraft::core Qt6::Core)

# Native macOS LaunchServices (file associations / default apps)
if(APPLE)
  set_source_files_properties(src/PlatformMac.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
  foreach(t updraft_uds_runtime updraft_uds_runtime_static)
    target_sources(${t} PRIVATE src/PlatformMac.mm)
    target_link_libraries(${t} PRIVATE "-framework AppKit" "-framework UniformTypeIdentifiers")
  endforeach()
endif()

# Native Windows support (real registry, .lnk shortcuts, SCM). Off by default; see the top-level option.
if(UPDRAFT_WINDOWS_SUPPORT AND WIN32)
  foreach(t updraft_uds_runtime updraft_uds_runtime_static)
    target_sources(${t} PRIVATE src/RegistryWin.cpp src/PlatformWin.cpp)
    target_compile_definitions(${t} PRIVATE UPDRAFT_WINDOWS_SUPPORT)
    target_link_libraries(${t} PRIVATE ole32 shell32 advapi32)
  endforeach()
endif()
