# Where the fleet console and updraftctl keep a session token: the system's own store for secrets. Standard C++20 only.
updraft_add_library(secret_store
  SOURCES include/updraft/secret_store/MemoryStore.h include/updraft/secret_store/SecretStore.h src/MemoryStore.cpp src/SecretStore.cpp include/updraft/secret_store/FileStore.h src/FileStore.cpp include/updraft/secret_store/Vault.h src/Vault.cpp
          $<$<PLATFORM_ID:Darwin>:${CMAKE_CURRENT_SOURCE_DIR}/src/KeychainStore.cpp>
          $<$<PLATFORM_ID:Windows>:${CMAKE_CURRENT_SOURCE_DIR}/src/CredentialStore.cpp>
          $<$<PLATFORM_ID:Linux>:${CMAKE_CURRENT_SOURCE_DIR}/src/SecretServiceStore.cpp>
  PUBLIC_LIBS Updraft::base
  PRIVATE_LIBS $<$<PLATFORM_ID:Windows>:advapi32> ${CMAKE_DL_LIBS} "$<$<PLATFORM_ID:Darwin>:-framework Security;-framework CoreFoundation>")
