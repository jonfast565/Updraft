# The system's own package managers behind one interface, os_packages::PackageManager: a class for each of them, a list of them all
# (PackageManagers), and what asks the installed one (PackageQuery, PackageHolds). A new one gets a class and a line in the list.
updraft_add_library(os_packages
  SOURCES include/updraft/os_packages/PackageManager.h src/PackageManager.cpp include/updraft/os_packages/WaitingUpdates.h
          include/updraft/os_packages/PackageManagers.h src/PackageManagers.cpp include/updraft/os_packages/PackageQuery.h src/PackageQuery.cpp
          include/updraft/os_packages/PackageHolds.h src/PackageHolds.cpp
          include/updraft/os_packages/Apt.h src/Apt.cpp include/updraft/os_packages/Rpm.h src/Rpm.cpp
          include/updraft/os_packages/DnfFamily.h src/DnfFamily.cpp include/updraft/os_packages/Dnf.h src/Dnf.cpp include/updraft/os_packages/Yum.h
          include/updraft/os_packages/Zypper.h src/Zypper.cpp include/updraft/os_packages/Brew.h src/Brew.cpp
          include/updraft/os_packages/Winget.h src/Winget.cpp include/updraft/os_packages/Pkgman.h src/Pkgman.cpp
  PUBLIC_LIBS Updraft::base Updraft::fleet)
