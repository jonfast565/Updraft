# Server settings for TLS, signature checks for company sign-in, on OpenSSL 3. vcpkg provides openssl; on macOS, Homebrew's openssl@3.
list(APPEND CMAKE_PREFIX_PATH /opt/homebrew/opt/openssl@3 /usr/local/opt/openssl@3)
if(APPLE AND NOT OPENSSL_ROOT_DIR)
  foreach(dir /opt/homebrew/opt/openssl@3 /usr/local/opt/openssl@3)
    if(EXISTS ${dir}/include/openssl/ssl.h)
      set(OPENSSL_ROOT_DIR ${dir})
      break()
    endif()
  endforeach()
endif()
find_package(OpenSSL 3 REQUIRED)
updraft_add_library(tls_openssl
  SOURCES include/updraft/tls_openssl/OpenSsl.h src/OpenSsl.cpp src/Handles.h include/updraft/tls_openssl/JwsKey.h src/JwsKey.cpp
  PRIVATE_LIBS Updraft::base OpenSSL::SSL OpenSSL::Crypto)
