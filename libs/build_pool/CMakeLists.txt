# Virtual machines that exist for one build (docs/build-pool.md): what is to be done next with each (PoolPlan, no network and no clock of
# its own), what is known of them on the disk (PoolRecord), and the two it works with, behind interfaces: the host of the VMs (BuildHost)
# and whoever gives out the jobs (RunnerSource, GitHubRunners).
find_package(OpenSSL 3 REQUIRED)   # its place was found in libs/tls_openssl
updraft_add_library(build_pool
  SOURCES include/updraft/build_pool/BuildHost.h
          include/updraft/build_pool/BuildVm.h
          include/updraft/build_pool/GitHubApp.h
          include/updraft/build_pool/GitHubRunners.h
          include/updraft/build_pool/Pool.h
          include/updraft/build_pool/PoolPlan.h
          include/updraft/build_pool/PoolRecord.h
          include/updraft/build_pool/PoolSettings.h
          include/updraft/build_pool/PoolState.h
          include/updraft/build_pool/RunnerSource.h
          src/BuildVm.cpp
          src/GitHubApp.cpp
          src/GitHubRunners.cpp
          src/Pool.cpp
          src/PoolPlan.cpp
          src/PoolRecord.cpp
          src/PoolSettings.cpp
  PUBLIC_LIBS Updraft::base
  PRIVATE_LIBS Updraft::io_curl OpenSSL::Crypto)
target_include_directories(updraft_build_pool PRIVATE ${PROJECT_SOURCE_DIR}/libs/tls_openssl/src)   # Handles.h
