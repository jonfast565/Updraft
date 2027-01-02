updraft_add_library(agent_work
  SOURCES
 src/VmDesk.cpp include/updraft/agent_work/VmDesk.h src/NetbootDesk.cpp include/updraft/agent_work/NetbootDesk.h src/PackageDesk.cpp include/updraft/agent_work/PackageDesk.h src/PackageJob.cpp include/updraft/agent_work/PackageJob.h src/PackageRunner.cpp include/updraft/agent_work/PackageRunner.h src/PackageProducts.cpp include/updraft/agent_work/PackageProducts.h src/VmRunner.cpp src/vm/VmGround.cpp src/vm/VmGround.h src/vm/VmMaker.cpp src/vm/VmMaker.h src/vm/VmPicture.cpp src/vm/VmPicture.h src/vm/VmRecord.cpp src/vm/VmRecord.h src/vm/VmRefusals.cpp src/vm/VmRefusals.h src/vm/VmSourceFinder.cpp src/vm/VmSourceFinder.h src/vm/VmStep.h src/vm/VmWork.cpp src/vm/VmWork.h include/updraft/agent_work/VmRunner.h src/BootFiles.cpp src/NetbootPlan.cpp include/updraft/agent_work/BootFiles.h include/updraft/agent_work/NetbootPlan.h src/BootServer.cpp src/HelperLink.cpp include/updraft/agent_work/HelperLink.h include/updraft/agent_work/BootServer.h




          src/NewBridge.h src/NewBridge.cpp src/PveChanges.h src/PveChanges.cpp include/updraft/agent_work/ProxmoxBuildNet.h src/ProxmoxBuildNet.cpp src/ProxmoxAdopt.cpp include/updraft/agent_work/GitHubSetup.h src/GitHubSetup.cpp src/PoolKeeper.cpp include/updraft/agent_work/PoolKeeper.h src/ProxmoxBuilds.cpp include/updraft/agent_work/ProxmoxBuilds.h
    src/ProxmoxSetup.cpp include/updraft/agent_work/ProxmoxSetup.h
  PUBLIC_LIBS Updraft::base Updraft::agent_run Updraft::machine_facts Updraft::agent_config Updraft::fleet Updraft::os_packages Updraft::vm_hosts Updraft::build_pool Updraft::model Updraft::state
              Updraft::ipc Updraft::boot_net Updraft::io Updraft::httpserver)
