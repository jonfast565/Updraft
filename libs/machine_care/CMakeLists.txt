updraft_add_library(machine_care
  SOURCES
 src/ServiceManager.cpp src/services/HaikuService.cpp src/services/LaunchdService.cpp src/services/SystemdService.cpp src/services/WindowsService.cpp src/StoredValues.cpp include/updraft/machine_care/StoredValues.h include/updraft/machine_care/ServiceSpec.h include/updraft/machine_care/ServiceManager.h
          src/AccountSystem.cpp src/MacAccounts.cpp src/LinuxAccounts.cpp include/updraft/machine_care/AccountSystem.h include/updraft/machine_care/LinuxAccounts.h include/updraft/machine_care/MacAccounts.h src/SudoRules.cpp include/updraft/machine_care/SudoRules.h src/AccountKeeper.cpp include/updraft/machine_care/AdminTerms.h src/AdminTerms.cpp include/updraft/machine_care/AccountKeeper.h




 src/LineReader.cpp src/ManagedSystem.cpp src/SystemTools.cpp include/updraft/machine_care/ManagedSystem.h include/updraft/machine_care/SystemTools.h
 src/LinuxFirewall.cpp src/Listener.cpp src/MacFirewall.cpp src/UfwRule.cpp src/WindowsFirewall.cpp include/updraft/machine_care/LinuxFirewall.h include/updraft/machine_care/Listener.h include/updraft/machine_care/MacFirewall.h include/updraft/machine_care/WindowsFirewall.h src/LinuxScreenLock.cpp src/PreferencePart.cpp src/RegistryPart.cpp src/SystemParts.cpp src/WindowsScreenLock.cpp include/updraft/machine_care/LinuxScreenLock.h include/updraft/machine_care/PreferencePart.h include/updraft/machine_care/RegistryPart.h include/updraft/machine_care/SystemParts.h include/updraft/machine_care/WindowsScreenLock.h src/SystemWindows.cpp
 src/Access.cpp src/FilePart.cpp src/ServicePart.cpp src/SystemServices.cpp include/updraft/machine_care/FilePart.h include/updraft/machine_care/ServicePart.h include/updraft/machine_care/SystemServices.h
          src/SystemdMachine.cpp include/updraft/machine_care/SystemdMachine.h src/LaunchdMachine.cpp include/updraft/machine_care/LaunchdMachine.h src/Events.cpp src/WindowsMachine.cpp
  PUBLIC_LIBS Updraft::base Updraft::machine_facts Updraft::fleet Updraft::model Updraft::uds_runtime
              Updraft::io Updraft::manage
  PRIVATE_LIBS Updraft::bundle)
if(WIN32)
  target_sources(updraft_machine_care PRIVATE src/AccountsWindows.cpp)
  target_link_libraries(updraft_machine_care PRIVATE ole32 oleaut32 advapi32 iphlpapi ws2_32 netapi32 wevtapi)
endif()
