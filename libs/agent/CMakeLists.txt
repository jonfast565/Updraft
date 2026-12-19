updraft_add_library(agent
  SOURCES include/updraft/agent/AgentConfig.h include/updraft/agent/AgentEngine.h include/updraft/agent/AgentService.h
          src/AgentConfig.cpp src/AgentEngine.cpp src/AgentService.cpp src/ReportOutbox.cpp src/ReportFacts.cpp src/PackageCache.cpp include/updraft/agent/HoldRule.h src/InstallGate.cpp src/PolicyTarget.cpp include/updraft/agent/PolicyTarget.h include/updraft/agent/InstallGate.h include/updraft/agent/PackageCache.h include/updraft/agent/ReportFacts.h include/updraft/agent/ReportOutbox.h src/ServiceUnit.cpp src/Schedule.cpp src/StatePrep.cpp src/TelemetryCollector.cpp src/CommandExecutor.cpp src/ExternalInstaller.cpp include/updraft/agent/ExternalInstaller.h include/updraft/agent/CommandExecutor.h include/updraft/agent/TelemetryCollector.h include/updraft/agent/StatePrep.h include/updraft/agent/Schedule.h include/updraft/agent/ServiceUnit.h
  PUBLIC_LIBS Updraft::core Updraft::fleet Updraft::model Updraft::state Updraft::github Updraft::transfer Updraft::uds_runtime
              Updraft::uds_persist Updraft::setup Updraft::swap Updraft::ipc_qt Updraft::io Qt6::Network Qt6::Core
  PRIVATE_LIBS Updraft::io_qt)
