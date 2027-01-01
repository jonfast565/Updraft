if(WIN32)
  set(_programs src/system/WindowsPrograms.cpp)
elseif(APPLE)
  set(_programs src/system/MacPrograms.cpp)
elseif(NOT HAIKU)
  set(_programs src/system/LinuxPrograms.cpp)
endif()
updraft_add_library(agent_run
  SOURCES
 src/OutputChunker.cpp src/ScriptResult.cpp src/ScriptRunner.cpp src/CommandReports.cpp include/updraft/agent_run/CommandReports.h include/updraft/agent_run/OutputChunker.h include/updraft/agent_run/ScriptChunk.h include/updraft/agent_run/ScriptResult.h include/updraft/agent_run/ScriptRunner.h src/ExternalInstaller.cpp src/OutputLines.cpp include/updraft/agent_run/ExternalInstaller.h include/updraft/agent_run/ExternalResult.h

          src/Authenticode.h src/Authenticode.cpp src/Names.cpp src/TrustCheck.cpp src/AppImage.cpp include/updraft/agent_run/AppImage.h src/OpenPrograms.cpp src/system/ProgramList.cpp ${_programs} include/updraft/agent_run/OpenPrograms.h



          src/ScriptSecrecy.cpp include/updraft/agent_run/ScriptSecrecy.h
          src/FileJobs.cpp include/updraft/agent_run/FileJobs.h
          src/MachineFiles.cpp include/updraft/agent_run/MachineFiles.h
  PUBLIC_LIBS Updraft::base Updraft::files Updraft::io Updraft::agent_config Updraft::fleet Updraft::model
              Updraft::mac_apps)
if(WIN32)
  target_link_libraries(updraft_agent_run PRIVATE wintrust crypt32 psapi)
endif()
