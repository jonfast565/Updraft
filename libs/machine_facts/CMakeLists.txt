# What only the operating system can say: a class for each, built where it belongs (src/system/FactSource.h).
if(WIN32)
  set(_system src/system/WindowsFacts.cpp src/system/WindowsDisks.cpp src/system/WindowsPosture.cpp src/Machine.cpp src/Field.cpp)
elseif(APPLE)
  set(_system src/system/PosixFacts.cpp src/system/MacFacts.cpp)
elseif(HAIKU)
  set(_system src/system/PosixFacts.cpp src/system/HaikuFacts.cpp)
else()
  set(_system src/system/PosixFacts.cpp src/system/LinuxFacts.cpp)
endif()
updraft_add_library(machine_facts
  SOURCES ${_system} src/system/FactSource.cpp
 src/TelemetryCollector.cpp src/GuestProbe.cpp include/updraft/machine_facts/GuestProbe.h src/ThisBoot.cpp include/updraft/machine_facts/ThisBoot.h include/updraft/machine_facts/OwnedVm.h include/updraft/machine_facts/TelemetryCollector.h
          src/PostureParser.cpp include/updraft/machine_facts/PostureFact.h include/updraft/machine_facts/PostureParser.h src/BlockDevices.cpp include/updraft/machine_facts/BlockDevices.h src/LinuxPosture.cpp src/Posture.cpp src/PostureCollector.cpp include/updraft/machine_facts/Posture.h include/updraft/machine_facts/PostureCollector.h include/updraft/machine_facts/PostureRunner.h include/updraft/machine_facts/BackgroundFact.h include/updraft/machine_facts/ComApartment.h src/DiskCollector.cpp src/LinuxDisks.cpp include/updraft/machine_facts/DiskCollector.h

 src/OsUpdates.cpp src/UpdateHolds.cpp



 src/NetworkCard.cpp include/updraft/machine_facts/NetworkCard.h
          src/ComputerProbe.cpp include/updraft/machine_facts/ComputerProbe.h
          src/IniText.cpp src/MacPreferences.cpp src/SystemHost.cpp src/WindowsHost.cpp include/updraft/machine_facts/IniText.h include/updraft/machine_facts/MacPreferences.h include/updraft/machine_facts/SystemHost.h include/updraft/machine_facts/WindowsHost.h src/LinuxFiles.cpp src/LinuxUpdates.cpp src/MacUpdates.cpp src/WindowsUpdates.cpp src/WindowsValues.cpp include/updraft/machine_facts/LinuxFiles.h include/updraft/machine_facts/LinuxUpdates.h include/updraft/machine_facts/MacUpdates.h include/updraft/machine_facts/WindowsUpdates.h include/updraft/machine_facts/WindowsValues.h
          src/SystemRecordFile.cpp include/updraft/machine_facts/SystemRecordFile.h
  PUBLIC_LIBS Updraft::base Updraft::agent_config Updraft::fleet Updraft::os_packages Updraft::vm_hosts Updraft::model Updraft::uds_runtime
              Updraft::io)
if(WIN32)
  target_link_libraries(updraft_machine_facts PRIVATE ole32 oleaut32 wbemuuid advapi32 iphlpapi ws2_32 wtsapi32)
elseif(APPLE)
  target_link_libraries(updraft_machine_facts PRIVATE "-framework IOKit" "-framework CoreFoundation" "-framework SystemConfiguration")
endif()
