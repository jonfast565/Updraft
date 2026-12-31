updraft_add_library(agent_install
  SOURCES
 src/WorkerHost.cpp
          src/ways/FeatureWay.cpp src/ways/InstallWays.cpp src/ways/OwnUpdateWay.cpp src/ways/PackageWay.cpp src/ways/RemovalWay.cpp src/ways/VendorWay.cpp
          src/JobTeller.cpp src/ReleaseLookup.cpp include/updraft/agent_install/InstallCourse.h include/updraft/agent_install/JobTeller.h
          include/updraft/agent_install/HealthProbe.h
          include/updraft/agent_install/HeldRelease.h
          include/updraft/agent_install/InstallDesk.h
          include/updraft/agent_install/InstallHost.h
          include/updraft/agent_install/InstallJob.h
          include/updraft/agent_install/InstallSpec.h
          include/updraft/agent_install/InstallWork.h include/updraft/agent_install/VendorWork.h
          include/updraft/agent_install/InstallWorker.h
          include/updraft/agent_install/OwnDebs.h
          include/updraft/agent_install/PackageFetch.h
          include/updraft/agent_install/ReleaseCheck.h
          include/updraft/agent_install/VendorInstalls.h
          include/updraft/agent_install/WorkAnswer.h
          src/HealthProbe.cpp
          src/HeldRelease.cpp
          src/InstallDesk.cpp include/updraft/agent_install/InstallQueue.h src/InstallQueue.cpp include/updraft/agent_install/FailedInstalls.h src/FailedInstalls.cpp
          src/InstallWorker.cpp
          src/OwnDebs.cpp
          src/PackageFetch.cpp
          src/ReleaseCheck.cpp
          src/VendorInstalls.cpp src/PackageCache.cpp include/updraft/agent_install/HoldRule.h include/updraft/agent_install/PackageCache.h src/InstallLogStream.cpp src/ApprovedPackage.cpp include/updraft/agent_install/ApprovedPackage.h include/updraft/agent_install/InstallLogStream.h src/SelfUpdate.cpp src/PendingRelease.cpp include/updraft/agent_install/PendingRelease.h src/InstallLogs.cpp include/updraft/agent_install/SelfUpdate.h include/updraft/agent_install/InstallLogs.h




 src/NearbyFetch.cpp include/updraft/agent_install/NearbyFetch.h
 src/Removal.cpp include/updraft/agent_install/Removal.h
 src/OwnPackage.cpp include/updraft/agent_install/OwnPackage.h src/OwnUpdate.cpp include/updraft/agent_install/OwnUpdate.h src/OwnParts.cpp include/updraft/agent_install/OwnParts.h
  PUBLIC_LIBS Updraft::base Updraft::package Updraft::agent_run Updraft::machine_care Updraft::agent_config Updraft::os_packages Updraft::model Updraft::state Updraft::github Updraft::transfer Updraft::uds_runtime
              Updraft::uds_persist Updraft::setup Updraft::swap Updraft::io Updraft::mac_apps)
if(WIN32)
  target_link_libraries(updraft_agent_install PRIVATE msi)
endif()
