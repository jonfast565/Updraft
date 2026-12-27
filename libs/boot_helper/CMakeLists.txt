# Root's part of a boot server whose agent is a user's: dnsmasq on one network that a file of root's names, and the setup that writes it.
# Standard C++20, and nothing of the agent, the fleet, HTTP or keys: this runs as root and takes orders from a program that does not.
updraft_add_library(boot_helper STATIC_TWIN
  SOURCES include/updraft/boot_helper/HelperConfig.h include/updraft/boot_helper/HelperPlaces.h src/HelperConfig.cpp src/HelperPlaces.cpp include/updraft/boot_helper/BootHelper.h src/BootHelper.cpp
          include/updraft/boot_helper/HelperSetup.h src/HelperSetup.cpp src/RightsOf.cpp
  PUBLIC_LIBS Updraft::boot_net Updraft::ipc)
