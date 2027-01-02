updraft_add_library(agent_config
  SOURCES include/updraft/agent_config/AgentConfig.h include/updraft/agent_config/ProductConfig.h
          src/AgentConfig.cpp src/ConfigReader.cpp src/VmsReader.h src/VmsReader.cpp src/Value.cpp src/DesktopConfig.cpp
 src/ProxySpec.cpp src/NetbootConfig.cpp src/NetbootReader.cpp src/WindowsSource.cpp include/updraft/agent_config/NetbootConfig.h include/updraft/agent_config/WindowsSource.h include/updraft/agent_config/ProxySpec.h




          src/Address.cpp src/NearbyConfig.cpp include/updraft/agent_config/NearbyConfig.h
 src/MachineIdentity.cpp include/updraft/agent_config/MachineIdentity.h
          src/WakeLine.cpp include/updraft/agent_config/WakeLine.h
  PUBLIC_LIBS Updraft::base Updraft::fleet Updraft::os_packages Updraft::vm_hosts Updraft::build_pool Updraft::model Updraft::github Updraft::uds_runtime
              Updraft::boot_net Updraft::io Updraft::live Updraft::manage
  PRIVATE_LIBS Updraft::certs Updraft::bundle)
if(WIN32)
  target_link_libraries(updraft_agent_config PRIVATE ws2_32)
endif()
