# The network side of a boot server: what the network is, dnsmasq's config, and dnsmasq itself. Standard C++20;
# little enough that root can run it.
updraft_add_library(boot_net STATIC_TWIN
  SOURCES include/updraft/boot_net/Ipv4.h src/Ipv4.cpp include/updraft/boot_net/BootNetwork.h src/BootNetwork.cpp
          include/updraft/boot_net/DnsmasqConfig.h src/DnsmasqConfig.cpp include/updraft/boot_net/DnsmasqRunner.h src/DnsmasqRunner.cpp
          include/updraft/boot_net/MachO.h src/MachO.cpp include/updraft/boot_net/DnsmasqProgram.h src/DnsmasqProgram.cpp
          include/updraft/boot_net/HelperWire.h src/HelperWire.cpp
  PUBLIC_LIBS Updraft::base)
