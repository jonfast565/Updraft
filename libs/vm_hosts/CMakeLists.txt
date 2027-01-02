# The programs and servers that run virtual machines, behind one interface, vm_hosts::VmHost: a class for each of them, a list of them
# all (VmHosts), and what they share (disk images, boot disks, snapshots). A new one gets a class and a line in the list.
updraft_add_library(vm_hosts
  SOURCES include/updraft/vm_hosts/BootDisk.h
          include/updraft/vm_hosts/DiskImage.h
          include/updraft/vm_hosts/FusionHost.h
          include/updraft/vm_hosts/HyperVHost.h
          include/updraft/vm_hosts/LibvirtHost.h
          include/updraft/vm_hosts/LibvirtXml.h
          include/updraft/vm_hosts/ProxmoxApi.h
          include/updraft/vm_hosts/ProxmoxHost.h
          include/updraft/vm_hosts/QemuHost.h
          include/updraft/vm_hosts/QmpClient.h
          include/updraft/vm_hosts/TartHost.h
          include/updraft/vm_hosts/UtmHost.h
          include/updraft/vm_hosts/VirtualBoxHost.h
          include/updraft/vm_hosts/VmCreate.h
          include/updraft/vm_hosts/VmCreated.h
          include/updraft/vm_hosts/VmFolder.h
          include/updraft/vm_hosts/VmHost.h
          include/updraft/vm_hosts/VmOther.h
          include/updraft/vm_hosts/VmPower.h
          include/updraft/vm_hosts/VmSnapshot.h
          include/updraft/vm_hosts/VmSnapshotList.h
          include/updraft/vm_hosts/VmSnapshots.h
          include/updraft/vm_hosts/VmSource.h
          include/updraft/vm_hosts/VmSpace.h
          src/BootDisk.cpp
          src/DiskImage.cpp
          src/DomainWriter.cpp
          src/DomainWriter.h
          src/FusionHost.cpp
          src/GuestType.h
          src/HyperVHost.cpp
          src/LibvirtHost.cpp
          src/LibvirtXml.cpp
          src/MemoryName.h
          src/NetworkKind.h
          src/OsType.h
          src/ProxmoxApi.cpp
          src/ProxmoxConfig.cpp src/ProxmoxHost.cpp include/updraft/vm_hosts/ProxmoxServer.h src/ProxmoxServer.cpp
          src/QemuHost.cpp
          src/QmpClient.cpp
          src/TartHost.cpp
          src/UtmHost.cpp
          src/VirtualBoxHost.cpp
          src/VmFolder.cpp
          src/VmHost.cpp
          src/VmSnapshotList.cpp
          src/VmSnapshots.cpp
          src/VmSpace.cpp
          src/Wire.cpp
          src/Wire.h
          include/updraft/vm_hosts/VmSettings.h src/VmSettings.cpp include/updraft/vm_hosts/VmHostKind.h
          include/updraft/vm_hosts/VmHosts.h src/VmHosts.cpp
  PUBLIC_LIBS Updraft::base Updraft::fleet Updraft::io
  PRIVATE_LIBS Updraft::io_curl Updraft::pugixml)
